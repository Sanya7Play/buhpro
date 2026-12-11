import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { callBuhProApi, getLatestWindowsRelease } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function GET() {
	const cookieStore = await cookies();
	let accessToken = cookieStore.get("buhpro_access")?.value;
	const refreshToken = cookieStore.get("buhpro_refresh")?.value;
	if (!accessToken) return NextResponse.json({ error: "Требуется вход." }, { status: 401 });

	try {
		let profile = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		if (profile.status === 401 && refreshToken) {
			const refresh = await callBuhProApi("/api/auth/v1/refresh", "POST", { body: { refreshToken } });
			const nextAccess = refresh.body.accessToken;
			const nextRefresh = refresh.body.refreshToken;
			if (refresh.status !== 200 || typeof nextAccess !== "string" || typeof nextRefresh !== "string") {
				cookieStore.delete("buhpro_access");
				cookieStore.delete("buhpro_refresh");
				return NextResponse.json({ error: "Сессия истекла. Войдите снова." }, { status: 401 });
			}
			accessToken = nextAccess;
			const secure = process.env.NODE_ENV === "production";
			cookieStore.set("buhpro_access", nextAccess, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: Number(refresh.body.expiresIn) || 3600 });
			cookieStore.set("buhpro_refresh", nextRefresh, { httpOnly: true, secure, sameSite: "lax", path: "/", maxAge: 30 * 24 * 60 * 60 });
			profile = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		}
		if (profile.status !== 200 || !profile.body.profile || typeof profile.body.profile !== "object") {
			return NextResponse.json({ error: "Не удалось загрузить профиль." }, { status: profile.status === 401 ? 401 : 502 });
		}
		const subscription = await callBuhProApi("/api/subscription/v1/me", "GET", { accessToken });
		if (subscription.status !== 200) return NextResponse.json({ error: "Не удалось загрузить подписку." }, { status: 502 });
		const release = await getLatestWindowsRelease();
		return NextResponse.json({ profile: profile.body.profile, subscription: subscription.body.subscription, release }, { headers: { "Cache-Control": "no-store" } });
	} catch {
		return NextResponse.json({ error: "Сервис аккаунта временно недоступен." }, { status: 502, headers: { "Cache-Control": "no-store" } });
	}
}
