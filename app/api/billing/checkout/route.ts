import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { randomUUID } from "node:crypto";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

const subscriptionAmount = "199.00";

export async function POST() {
	const shopId = process.env.YOOKASSA_SHOP_ID;
	const secretKey = process.env.YOOKASSA_SECRET_KEY;
	const siteUrl = process.env.BUHPRO_SITE_URL;
	if (!shopId || !secretKey || !siteUrl) {
		return NextResponse.json({ error: "Оплата пока не настроена." }, { status: 503 });
	}

	const cookieStore = await cookies();
	const accessToken = cookieStore.get("buhpro_access")?.value;
	if (!accessToken) return NextResponse.json({ error: "Войдите в аккаунт." }, { status: 401 });

	try {
		const profileResult = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		const profile = profileResult.body.profile;
		if (profileResult.status !== 200 || !profile || typeof profile !== "object") {
			return NextResponse.json({ error: "Не удалось проверить аккаунт." }, { status: profileResult.status === 401 ? 401 : 502 });
		}
		const user = profile as Record<string, unknown>;
		if (typeof user.id !== "string" || typeof user.email !== "string") {
			return NextResponse.json({ error: "В профиле не найдены данные аккаунта." }, { status: 502 });
		}

		const returnUrl = new URL("/profile?payment=return", siteUrl).toString();
		const idempotenceKey = randomUUID();
		const response = await fetch("https://api.yookassa.ru/v3/payments", {
			method: "POST",
			headers: {
				Authorization: `Basic ${Buffer.from(`${shopId}:${secretKey}`).toString("base64")}`,
				"Content-Type": "application/json",
				"Idempotence-Key": idempotenceKey,
			},
			body: JSON.stringify({
				amount: { value: subscriptionAmount, currency: "RUB" },
				capture: true,
				confirmation: { type: "redirect", return_url: returnUrl },
				description: "Подписка BuhPro на 30 дней",
				metadata: { userId: user.id, email: user.email, plan: "30-days" },
			}),
			cache: "no-store",
		});
		const payment = (await response.json()) as {
			confirmation?: { confirmation_url?: string };
			status?: string;
		};
		const confirmationUrl = payment.confirmation?.confirmation_url;
		if (!response.ok || payment.status !== "pending" || typeof confirmationUrl !== "string") {
			return NextResponse.json({ error: "ЮKassa не смогла создать платёж." }, { status: 502 });
		}
		return NextResponse.json({ confirmationUrl }, { headers: { "Cache-Control": "no-store" } });
	} catch {
		return NextResponse.json({ error: "Не удалось создать платёж. Попробуйте позже." }, { status: 502 });
	}
}
