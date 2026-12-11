"use client";

import Link from "next/link";
import { useEffect, useState, type FormEvent } from "react";
import {Loader} from "lucide-react";

const fieldClass =
	"mt-1.5 block h-12 w-full rounded-xl border border-slate-200 bg-white px-4 text-base outline-none placeholder:text-slate-400 focus:border-violet-400 focus:ring-2 focus:ring-violet-100";

export default function RegisterForm({
	onSuccess,
	initialName = "",
	initialEmail = "",
}: {
	onSuccess?: () => void;
	initialName?: string;
	initialEmail?: string;
}) {
	const [error, setError] = useState("");
	const [submitting, setSubmitting] = useState(false);
	const [created, setCreated] = useState(false);
	const [displayName, setDisplayName] = useState("");
	const [email, setEmail] = useState("");

	useEffect(() => {
		const params = new URLSearchParams(window.location.search);
		setDisplayName(initialName || params.get("name") || "");
		setEmail(initialEmail || params.get("email") || "");
	}, [initialEmail, initialName]);

	async function handleSubmit(event: FormEvent<HTMLFormElement>) {
		event.preventDefault();
		setError("");
		setSubmitting(true);
		const formData = new FormData(event.currentTarget);
		const password = String(formData.get("password") ?? "");
		if (password !== String(formData.get("passwordConfirmation") ?? "")) {
			setError("Пароли не совпадают.");
			setSubmitting(false);
			return;
		}

		try {
			const response = await fetch("/api/auth/register", {
				method: "POST",
				headers: { "Content-Type": "application/json" },
				body: JSON.stringify({
					displayName: String(formData.get("displayName") ?? "").trim(),
					email: String(formData.get("email") ?? "").trim(),
					password,
				}),
			});
			const result = (await response.json()) as { error?: string };
			if (!response.ok) {
				setError(result.error ?? "Не удалось создать аккаунт.");
				return;
			}
			if (onSuccess) onSuccess();
			else setCreated(true);
		} catch {
			setError("Не удалось связаться с сервером. Попробуйте позже.");
		} finally {
			setSubmitting(false);
		}
	}

	if (created) {
		return (
			<div className="rounded-2xl border border-emerald-200 bg-emerald-50 p-5 text-emerald-900">
				<p className="font-semibold">Аккаунт создан.</p>
				<p className="mt-1 text-sm">Войдите, чтобы открыть профиль и скачать приложение.</p>
				<Link className="mt-4 inline-flex font-semibold underline" href="/login?registered=1">
					Перейти ко входу
				</Link>
			</div>
		);
	}

	return (
		<form className="space-y-4" onSubmit={handleSubmit}>
			<label className="block text-sm font-medium text-slate-700">
				Имя
				<input className={fieldClass} name="displayName" autoComplete="name" value={displayName} onChange={(event) => setDisplayName(event.target.value)} minLength={2} maxLength={80} required />
			</label>
			<label className="block text-sm font-medium text-slate-700">
				Электронная почта
				<input className={fieldClass} type="email" name="email" autoComplete="email" value={email} onChange={(event) => setEmail(event.target.value)} maxLength={254} required />
			</label>
			<label className="block text-sm font-medium text-slate-700">
				Пароль
				<input className={fieldClass} type="password" name="password" autoComplete="new-password" minLength={12} maxLength={128} required />
				<span className="mt-1 block text-xs font-normal text-slate-500">Не менее 12 символов.</span>
			</label>
			<label className="block text-sm font-medium text-slate-700">
				Повторите пароль
				<input className={fieldClass} type="password" name="passwordConfirmation" autoComplete="new-password" minLength={12} maxLength={128} required />
			</label>
			{error && <p className="rounded-xl bg-red-50 px-4 py-3 text-sm text-red-700" role="alert">{error}</p>}
			<button className="button w-full" type="submit" disabled={submitting}>
				{submitting ? <Loader className={'animate-spin'}/> : "Зарегистрироваться"}
			</button>
			<p className="text-center text-sm text-slate-500">
				Уже зарегистрированы? <span className="font-semibold text-violet-700">Войдите в аккаунт</span>
			</p>
		</form>
	);
}
