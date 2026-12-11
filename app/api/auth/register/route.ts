import { NextResponse } from "next/server";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function POST(request: Request) {
	let payload: unknown;
	try {
		payload = await request.json();
	} catch {
		return NextResponse.json({ error: "Проверьте заполненные поля." }, { status: 400 });
	}
	if (!payload || typeof payload !== "object" || Array.isArray(payload)) {
		return NextResponse.json({ error: "Проверьте заполненные поля." }, { status: 400 });
	}

	const { displayName, email, password } = payload as Record<string, unknown>;
	if (
		typeof displayName !== "string" || typeof email !== "string" || typeof password !== "string" ||
		displayName.trim().length < 2 || displayName.trim().length > 80 || email.trim().length > 254 ||
		password.length < 12 || password.length > 128
	) {
		return NextResponse.json({ error: "Укажите имя, корректную почту и пароль длиной от 12 до 128 символов." }, { status: 400 });
	}

	try {
		const result = await callBuhProApi("/api/auth/v1/register", "POST", {
			body: { displayName: displayName.trim(), email: email.trim(), password },
		});
		return NextResponse.json(result.body, { status: result.status, headers: { "Cache-Control": "no-store" } });
	} catch {
		return NextResponse.json({ error: "Сервис регистрации временно недоступен. Попробуйте позже." }, { status: 502 });
	}
}
