import { NextResponse } from "next/server";
import { callBuhProApi } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

const expectedAmount = "199.00";

export async function POST(request: Request) {
	let notification: unknown;
	try {
		notification = await request.json();
	} catch {
		return NextResponse.json({ error: "Некорректное уведомление." }, { status: 400 });
	}
	if (!notification || typeof notification !== "object") {
		return NextResponse.json({ error: "Некорректное уведомление." }, { status: 400 });
	}

	const payload = notification as { event?: unknown; object?: { id?: unknown } };
	if (payload.event !== "payment.succeeded") return NextResponse.json({ ok: true });
	const paymentId = payload.object?.id;
	const shopId = process.env.YOOKASSA_SHOP_ID;
	const secretKey = process.env.YOOKASSA_SECRET_KEY;
	const billingSecret = process.env.BUHPRO_BILLING_SECRET;
	if (typeof paymentId !== "string" || !shopId || !secretKey || !billingSecret) {
		return NextResponse.json({ error: "Уведомление невозможно обработать." }, { status: 503 });
	}

	try {
		const paymentResponse = await fetch(`https://api.yookassa.ru/v3/payments/${encodeURIComponent(paymentId)}`, {
			headers: { Authorization: `Basic ${Buffer.from(`${shopId}:${secretKey}`).toString("base64")}` },
			cache: "no-store",
		});
		if (!paymentResponse.ok) return NextResponse.json({ error: "Не удалось проверить платёж." }, { status: 503 });
		const payment = (await paymentResponse.json()) as {
			id?: unknown;
			status?: unknown;
			paid?: unknown;
			test?: unknown;
			amount?: { value?: unknown; currency?: unknown };
			metadata?: { userId?: unknown; plan?: unknown };
		};
		const testMode = process.env.YOOKASSA_TEST_MODE !== "false";
		if (
			payment.id !== paymentId || payment.status !== "succeeded" || payment.paid !== true ||
			payment.amount?.value !== expectedAmount || payment.amount.currency !== "RUB" ||
			payment.metadata?.plan !== "30-days" || typeof payment.metadata.userId !== "string" ||
			(testMode && payment.test !== true) || (!testMode && payment.test === true)
		) {
			return NextResponse.json({ error: "Платёж не прошёл проверку." }, { status: 400 });
		}

		const applied = await callBuhProApi("/api/subscription/v1/payment-grant", "POST", {
			billingSecret,
			body: { paymentId, userId: payment.metadata.userId, amountKopecks: 19900 },
		});
		if (applied.status !== 200 || applied.body.ok !== true) {
			return NextResponse.json({ error: "Не удалось продлить подписку." }, { status: 503 });
		}
		return NextResponse.json({ ok: true });
	} catch {
		return NextResponse.json({ error: "Ошибка обработки уведомления." }, { status: 503 });
	}
}
