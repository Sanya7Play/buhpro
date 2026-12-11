"use client";

import Link from "next/link";
import { useRouter } from "next/navigation";
import { ArrowLeft, ArrowUpRight, CalendarDays, Check, CircleAlert, Download, LogOut, Mail, UserRound } from "lucide-react";
import { useEffect, useState } from "react";

type ProfileData = {
	profile: { displayName: string; email: string; createdAt: string };
	subscription: { active: boolean; status: string; startsAt: number | null; expiresAt: number | null; remainingSeconds: number };
	release: { version: string; fileName: string; downloadPath: string } | null;
};

function formatDate(value: string | number) {
	const date = typeof value === "number" ? new Date(value * 1000) : new Date(value);
	return Number.isNaN(date.getTime()) ? "Не указана" : new Intl.DateTimeFormat("ru-RU", { dateStyle: "long" }).format(date);
}

function initials(name: string) {
	return name.trim().split(/\s+/).slice(0, 2).map((part) => part[0] ?? "").join("").toLocaleUpperCase("ru-RU");
}

export default function ProfileView() {
	const router = useRouter();
	const [data, setData] = useState<ProfileData | null>(null);
	const [error, setError] = useState("");
	const [loading, setLoading] = useState(true);
	const [loggingOut, setLoggingOut] = useState(false);
	const [paymentLoading, setPaymentLoading] = useState(false);
	const [paymentError, setPaymentError] = useState("");
	const trialDaysRemaining = data?.subscription.status === "trialing"
		? Math.ceil(data.subscription.remainingSeconds / (24 * 60 * 60))
		: 0;

	useEffect(() => {
		let mounted = true;
		fetch("/api/account/me", { cache: "no-store" })
			.then(async (response) => {
				const result = (await response.json()) as ProfileData & { error?: string };
				if (!response.ok) {
					if (response.status === 401) router.replace("/login");
					throw new Error(result.error ?? "Не удалось загрузить профиль.");
				}
				if (mounted) setData(result);
			})
			.catch((reason: unknown) => {
				if (mounted) setError(reason instanceof Error ? reason.message : "Не удалось загрузить профиль.");
			})
			.finally(() => {
				if (mounted) setLoading(false);
			});
		return () => {
			mounted = false;
		};
	}, [router]);

	async function logout() {
		setLoggingOut(true);
		try {
			await fetch("/api/auth/logout", { method: "POST" });
		} finally {
			router.replace("/");
			router.refresh();
		}
	}

	async function startPayment() {
		setPaymentLoading(true);
		setPaymentError("");
		try {
			const response = await fetch("/api/billing/checkout", { method: "POST" });
			const result = (await response.json()) as { confirmationUrl?: string; error?: string };
			if (!response.ok || !result.confirmationUrl) {
				setPaymentError(result.error ?? "Не удалось перейти к оплате.");
				return;
			}
			window.location.assign(result.confirmationUrl);
		} catch {
			setPaymentError("Не удалось связаться с сервисом оплаты.");
		} finally {
			setPaymentLoading(false);
		}
	}

	return (
		<section className="mx-auto w-[min(1000px,calc(100%-2rem))] py-10 sm:py-16">
			<Link className="inline-flex items-center gap-2 text-sm font-semibold text-slate-500 transition hover:text-violet-700" href="/#top">
				<ArrowLeft aria-hidden="true" size={18} /> На главную
			</Link>
			<div className="mt-8 flex flex-wrap items-end justify-between gap-4">
				<div>
					<p className="eyebrow">ЛИЧНЫЙ КАБИНЕТ</p>
					<h1 className="mt-2 text-3xl font-bold tracking-tight text-slate-900 sm:text-4xl">Профиль</h1>
				</div>
				{data && (
					<button
						className="inline-flex items-center gap-2 rounded-full px-3 py-2 text-sm font-semibold text-slate-500 transition hover:bg-white hover:text-slate-900"
						type="button"
						onClick={logout}
						disabled={loggingOut}
					>
						<LogOut size={16} /> {loggingOut ? "Выходим…" : "Выйти"}
					</button>
				)}
			</div>

			{loading && (
				<div className="mt-8 grid gap-5 lg:grid-cols-[1.05fr_0.95fr]">
					<div className="h-56 animate-pulse rounded-3xl bg-white" />
					<div className="h-56 animate-pulse rounded-3xl bg-white" />
				</div>
			)}
			{error && !loading && (
				<div className="mt-8 flex items-start gap-3 rounded-2xl border border-amber-200 bg-amber-50 p-5 text-amber-950">
					<CircleAlert className="mt-0.5 shrink-0" size={19} />
					<p className="text-sm">{error}</p>
				</div>
			)}

			{data && (
				<>
				<div className="mt-8 grid gap-5 lg:grid-cols-[1.05fr_0.95fr]">
					<section className="rounded-3xl border border-slate-200/80 bg-white p-6 shadow-[0_12px_40px_-32px_rgba(32,24,54,0.28)] sm:p-8">
						<div className="flex items-center gap-4">
							<div className="grid size-14 shrink-0 place-items-center rounded-2xl bg-violet-100 text-lg font-bold text-violet-800">
								{initials(data.profile.displayName) || <UserRound size={23} />}
							</div>
							<div className="min-w-0">
								<h2 className="truncate text-xl font-semibold text-slate-900">{data.profile.displayName}</h2>
								<p className="mt-0.5 truncate text-sm text-slate-500">Аккаунт BuhPro</p>
							</div>
						</div>
						<div className="mt-8 space-y-5 border-t border-slate-100 pt-6">
							<div className="flex items-start gap-3">
								<Mail className="mt-0.5 shrink-0 text-violet-700" size={20} />
								<div className="min-w-0">
									<p className="text-xs font-medium uppercase tracking-wide text-slate-400">Электронная почта</p>
									<p className="mt-1 break-all text-sm font-medium text-slate-800">{data.profile.email}</p>
								</div>
							</div>
							<div className="flex items-start gap-3">
								<CalendarDays className="mt-0.5 shrink-0 text-violet-700" size={20} />
								<div>
									<p className="text-xs font-medium uppercase tracking-wide text-slate-400">С нами с</p>
									<p className="mt-1 text-sm font-medium text-slate-800">{formatDate(data.profile.createdAt)}</p>
								</div>
							</div>
						</div>
					</section>

					<section className="rounded-3xl border border-violet-100 bg-linear-to-br from-violet-50 via-white to-white p-6 shadow-[0_12px_40px_-32px_rgba(32,24,54,0.28)] sm:p-8">
						<div className="flex items-start justify-between gap-3">
							<div>
								<p className="text-xs font-semibold uppercase tracking-wide text-violet-700">Доступ</p>
								<h2 className="mt-2 text-xl font-semibold text-slate-900">Подписка</h2>
							</div>
							<span className={`inline-flex items-center gap-1.5 rounded-full px-3 py-1 text-xs font-semibold ${data.subscription.active ? data.subscription.status === "trialing" ? "bg-violet-100 text-violet-800" : "bg-emerald-100 text-emerald-800" : "bg-slate-100 text-slate-600"}`}>
								{data.subscription.active ? <Check size={14} /> : <CircleAlert size={14} />}
								{data.subscription.status === "trialing" && data.subscription.active ? "Пробный период" : data.subscription.active ? "Активна" : "Не активна"}
							</span>
						</div>
						<p className="mt-5 max-w-sm text-sm leading-6 text-slate-600">
							{data.subscription.status === "trialing" && data.subscription.active
								? "Сейчас действует бесплатный пробный период."
								: data.subscription.active
									? "Доступ к приложению открыт."
									: "Для работы в приложении потребуется активная подписка."}
						</p>
						{data.subscription.status === "trialing" && data.subscription.active && (
							<p className="mt-2 text-sm font-medium text-violet-700">
								Осталось дней: {trialDaysRemaining}
							</p>
						)}
						{data.subscription.expiresAt && data.subscription.expiresAt > 0 && (
							<div className="mt-6 border-t border-violet-100 pt-4">
								<p className="text-xs text-slate-500">{data.subscription.status === "trialing" ? "Пробный период до" : "Действует до"}</p>
								<p className="mt-1 font-semibold text-slate-900">{formatDate(data.subscription.expiresAt)}</p>
							</div>
						)}
						<p className="mt-5 text-xs leading-5 text-slate-500">
							Разовое продление на 30 дней — 199 ₽. Автоматического списания нет.
						</p>
						<button
							className="button mt-3 inline-flex w-full items-center justify-center gap-2"
							type="button"
							onClick={startPayment}
							disabled={paymentLoading}
						>
							{paymentLoading ? "Переход к оплате…" : "Оплатить 30 дней — 199 ₽"}
							{!paymentLoading && <ArrowUpRight aria-hidden="true" size={16} />}
						</button>
						{paymentError && <p className="mt-2 text-sm text-red-700" role="alert">{paymentError}</p>}
					</section>
				</div>

					<section className="mt-5 flex flex-col justify-between gap-6 rounded-3xl bg-linear-to-br from-violet-950 via-violet-600 to-indigo-400 p-6 text-white shadow-[0_16px_50px_-30px_rgba(15,23,42,0.55)] sm:flex-row sm:items-center sm:p-8">
						<div className="flex items-start gap-4">
							<div className="grid size-12 shrink-0 place-items-center rounded-2xl bg-white/10 text-violet-200">
								<Download size={21} />
							</div>
							<div>
								<h2 className="text-lg font-semibold">Приложение для Windows</h2>
								<p className="mt-1 text-sm text-violet-100">
									{data.release ? `Версия ${data.release.version} · Windows 64-bit` : "Установщик сейчас недоступен"}
								</p>
							</div>
						</div>
						{data.release ? (
							<a className="inline-flex min-h-12 items-center justify-center gap-2 rounded-full bg-white px-5 font-semibold text-slate-900 transition hover:-translate-y-0.5 hover:bg-violet-100" href="/api/download/windows-x64">
								Скачать <Download size={17} />
							</a>
						) : (
							<span className="text-sm text-violet-100">Попробуйте позже</span>
						)}
					</section>
				</>
			)}
		</section>
	);
}
