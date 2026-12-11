import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function GET() {
	const cookieStore = await cookies();
	let accessToken = cookieStore.get("buhpro_access")?.value;
	const refreshToken = cookieStore.get("buhpro_refresh")?.value;
	if (!accessToken) return NextResponse.json({ authenticated: false }, { headers: { "Cache-Control": "no-store" } });

	try {
		let result = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		if (result.status === 401 && refreshToken) {
			const refreshed = await callBuhProApi("/api/auth/v1/refresh", "POST", { body: { refreshToken } });
			const nextAccess = refreshed.body.accessToken;
			const nextRefresh = refreshed.body.refreshToken;
			if (refreshed.status !== 200 || typeof nextAccess !== "string" || typeof nextRefresh !== "string") {
				cookieStore.delete("buhpro_access");
				cookieStore.delete("buhpro_refresh");
				return NextResponse.json({ authenticated: false }, { headers: { "Cache-Control": "no-store" } });
			}
			accessToken = nextAccess;
			const secure = process.env.NODE_ENV === "production";
			cookieStore.set("buhpro_access", nextAccess, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: Number(refreshed.body.expiresIn) || 3600 });
			cookieStore.set("buhpro_refresh", nextRefresh, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: 30 * 24 * 60 * 60 });
			result = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		}
		if (result.status !== 200 || !result.body.profile || typeof result.body.profile !== "object") {
			return NextResponse.json({ authenticated: false }, { headers: { "Cache-Control": "no-store" } });
		}
		const profile = result.body.profile as Record<string, unknown>;
		return NextResponse.json(
			{ authenticated: true, user: { displayName: profile.displayName, email: profile.email } },
			{ headers: { "Cache-Control": "no-store" } },
		);
	} catch {
		return NextResponse.json({ authenticated: false }, { status: 503, headers: { "Cache-Control": "no-store" } });
	}
}
