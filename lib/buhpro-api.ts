import "server-only";

import { constants, createDecipheriv, publicEncrypt, randomBytes, randomUUID } from "node:crypto";
import { readFile } from "node:fs/promises";
import type { IncomingMessage } from "node:http";
import { join } from "node:path";
import { request as httpsRequest } from "node:https";
import { Readable } from "node:stream";

const apiTimeoutMs = 12_000;
const maxJsonResponseBytes = 2 * 1024 * 1024;
const defaultApiUrl = "https://136.234.86.213:8443";

type JsonRecord = Record<string, unknown>;
type ApiResponse = { status: number; body: JsonRecord };
export type WindowsRelease = { version: string; fileName: string; downloadPath: string };

function apiUrl(path: string) {
	const url = new URL(path, process.env.BUHPRO_API_URL ?? defaultApiUrl);
	if (url.protocol !== "https:") throw new Error("BuhPro API must use HTTPS");
	return url;
}

async function publicFile(name: string) {
	return readFile(join(process.cwd(), "cert", name));
}

function header(headers: IncomingMessage["headers"], name: string) {
	const value = headers[name.toLowerCase()];
	return Array.isArray(value) ? value[0] : value;
}

function decryptResponse(ciphertext: Buffer, key: Buffer, requestId: string, headers: IncomingMessage["headers"]) {
	const iv = header(headers, "x-encryption-iv");
	const tag = header(headers, "x-encryption-tag");
	if (
		header(headers, "x-content-encryption")?.toUpperCase() !== "A256GCM" ||
		header(headers, "x-request-id") !== requestId ||
		header(headers, "x-encryption-aad-mode") !== "request-id-v1" ||
		!iv ||
		!tag
	) throw new Error("Invalid encrypted BuhPro API response");

	const decipher = createDecipheriv("aes-256-gcm", key, Buffer.from(iv, "base64url"));
	decipher.setAAD(Buffer.from(requestId));
	decipher.setAuthTag(Buffer.from(tag, "base64url"));
	return Buffer.concat([decipher.update(ciphertext), decipher.final()]);
}

function requestHttps(
	url: URL,
	options: { method: string; ca: Buffer; headers?: Record<string, string>; body?: Buffer; maxBytes?: number },
) {
	return new Promise<{ status: number; headers: IncomingMessage["headers"]; body: Buffer }>((resolve, reject) => {
		const request = httpsRequest(url, { method: options.method, ca: options.ca, headers: options.headers, timeout: apiTimeoutMs }, (response) => {
			const chunks: Buffer[] = [];
			let size = 0;
			response.on("data", (chunk: Buffer) => {
				size += chunk.length;
				if (size > (options.maxBytes ?? maxJsonResponseBytes)) {
					request.destroy(new Error("BuhPro response exceeded size limit"));
					return;
				}
				chunks.push(chunk);
			});
			response.on("end", () => resolve({ status: response.statusCode ?? 502, headers: response.headers, body: Buffer.concat(chunks) }));
			response.on("error", reject);
		});
		request.on("timeout", () => request.destroy(new Error("BuhPro API timed out")));
		request.on("error", reject);
		if (options.body) request.write(options.body);
		request.end();
	});
}

export async function callBuhProApi(
	path: string,
	method: "GET" | "POST",
	options: { body?: JsonRecord; accessToken?: string; billingSecret?: string } = {},
): Promise<ApiResponse> {
	const [ca, publicKey] = await Promise.all([publicFile("cert.pem"), publicFile("server_encryption_public.pem")]);
	const key = randomBytes(32);
	const requestId = randomUUID();
	const encryptedKey = publicEncrypt(
		{ key: publicKey, padding: constants.RSA_PKCS1_OAEP_PADDING, oaepHash: "sha256" },
		key,
	).toString("base64url");
	const body = options.body ? Buffer.from(JSON.stringify(options.body)) : undefined;
	const headers: Record<string, string> = {
		Accept: "application/json",
		"X-Content-Encryption": "A256GCM",
		"X-Encrypted-Key": encryptedKey,
		"X-Request-Id": requestId,
		"X-Encryption-AAD-Mode": "request-id-v1",
	};
	if (body) {
		headers["Content-Type"] = "application/json";
		headers["Content-Length"] = String(body.length);
	}
	if (options.accessToken) headers.Authorization = `Bearer ${options.accessToken}`;
	if (options.billingSecret) headers["X-Billing-Secret"] = options.billingSecret;

	const response = await requestHttps(apiUrl(path), { method, ca, headers, body });
	const plaintext = decryptResponse(response.body, key, requestId, response.headers);
	return { status: response.status, body: JSON.parse(plaintext.toString("utf8")) as JsonRecord };
}

export async function getLatestWindowsRelease(): Promise<WindowsRelease | null> {
	const result = await callBuhProApi("/api/app/v1/update?platform=windows-x64&version=0.0.0", "GET");
	const release = result.body.release;
	if (result.status !== 200 || !release || typeof release !== "object") return null;
	const { version, fileName, downloadPath } = release as Record<string, unknown>;
	if (
		typeof version !== "string" ||
		typeof fileName !== "string" ||
		!/^[A-Za-z0-9._-]+\.exe$/.test(fileName) ||
		typeof downloadPath !== "string" ||
		!/^\/api\/app\/v1\/packages\/[a-f0-9]{64}\/[A-Za-z0-9._-]+\.exe$/.test(downloadPath)
	) return null;
	return { version, fileName, downloadPath };
}

export async function openInstallerStream(downloadPath: string) {
	const ca = await publicFile("cert.pem");
	if (!/^\/api\/app\/v1\/packages\/[a-f0-9]{64}\/[A-Za-z0-9._-]+\.exe$/.test(downloadPath)) {
		throw new Error("Invalid installer path");
	}
	const url = apiUrl(downloadPath);
	return new Promise<{ status: number; headers: IncomingMessage["headers"]; body: Readable }>((resolve, reject) => {
		const request = httpsRequest(url, { method: "GET", ca, timeout: apiTimeoutMs }, (response) => {
			resolve({ status: response.statusCode ?? 502, headers: response.headers, body: response });
		});
		request.on("timeout", () => request.destroy(new Error("BuhPro download timed out")));
		request.on("error", reject);
		request.end();
	});
}

export function streamToWeb(stream: Readable) {
	return Readable.toWeb(stream) as ReadableStream<Uint8Array>;
}
