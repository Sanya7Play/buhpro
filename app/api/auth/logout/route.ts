import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function POST() {
	const cookieStore = await cookies();
	const accessToken = cookieStore.get("buhpro_access")?.value;
	if (accessToken) {
		try {
			await callBuhProApi("/api/auth/v1/logout", "POST", { body: {}, accessToken });
		} catch {
			cookieStore.delete("buhpro_access");
			cookieStore.delete("buhpro_refresh");
			return NextResponse.json({ error: "Не удалось завершить сессию на сервере." }, { status: 502 });
		}
	}
	cookieStore.delete("buhpro_access");
	cookieStore.delete("buhpro_refresh");
	return NextResponse.json({ ok: true }, { headers: { "Cache-Control": "no-store" } });
}
