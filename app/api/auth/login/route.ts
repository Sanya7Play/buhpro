import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function POST(request: Request) {
	let payload: unknown;
	try {
		payload = await request.json();
	} catch {
		return NextResponse.json({ error: "Проверьте email и пароль." }, { status: 400 });
	}
	if (!payload || typeof payload !== "object" || Array.isArray(payload)) {
		return NextResponse.json({ error: "Проверьте email и пароль." }, { status: 400 });
	}
	const { email, password } = payload as Record<string, unknown>;
	if (typeof email !== "string" || typeof password !== "string" || email.length > 254 || password.length > 128) {
		return NextResponse.json({ error: "Проверьте email и пароль." }, { status: 400 });
	}

	try {
		const result = await callBuhProApi("/api/auth/v1/login", "POST", { body: { email: email.trim(), password } });
		if (result.status !== 200) {
			return NextResponse.json(result.body, { status: result.status, headers: { "Cache-Control": "no-store" } });
		}
		const accessToken = result.body.accessToken;
		const refreshToken = result.body.refreshToken;
		if (typeof accessToken !== "string" || typeof refreshToken !== "string") {
			return NextResponse.json({ error: "Не удалось создать сессию." }, { status: 502 });
		}
		const cookieStore = await cookies();
		const secure = process.env.NODE_ENV === "production";
		cookieStore.set("buhpro_access", accessToken, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: Number(result.body.expiresIn) || 3600 });
		cookieStore.set("buhpro_refresh", refreshToken, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: 30 * 24 * 60 * 60 });
		return NextResponse.json({ user: result.body.user }, { headers: { "Cache-Control": "no-store" } });
	} catch {
		return NextResponse.json({ error: "Сервис входа временно недоступен. Попробуйте позже." }, { status: 502 });
	}
}
