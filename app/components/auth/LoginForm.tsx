"use client";

import Link from "next/link";
import { useRouter, useSearchParams } from "next/navigation";
import { useState, type FormEvent } from "react";
import {Loader} from "lucide-react";

const fieldClass =
	"mt-1.5 block h-12 w-full rounded-xl border border-slate-200 bg-white px-4 text-base outline-none placeholder:text-slate-400 focus:border-violet-400 focus:ring-2 focus:ring-violet-100";

type LoginFormProps = { onSuccess?: () => void; registered?: boolean };

export default function LoginForm({ onSuccess, registered = false }: LoginFormProps) {
	const router = useRouter();
	const searchParams = useSearchParams();
	const [error, setError] = useState("");
	const [submitting, setSubmitting] = useState(false);

	async function handleSubmit(event: FormEvent<HTMLFormElement>) {
		event.preventDefault();
		setError("");
		setSubmitting(true);
		const formData = new FormData(event.currentTarget);
		try {
			const response = await fetch("/api/auth/login", {
				method: "POST",
				headers: { "Content-Type": "application/json" },
				body: JSON.stringify({
					email: String(formData.get("email") ?? "").trim(),
					password: String(formData.get("password") ?? ""),
				}),
			});
			const result = (await response.json()) as { error?: string };
			if (!response.ok) {
				setError(result.error ?? "Не удалось войти.");
				return;
			}
			if (onSuccess) {
				onSuccess();
			} else {
				router.replace("/profile");
				router.refresh();
			}
		} catch {
			setError("Не удалось связаться с сервером. Попробуйте позже.");
		} finally {
			setSubmitting(false);
		}
	}

	return (
		<form className="space-y-4" onSubmit={handleSubmit}>
			{(registered || searchParams.get("registered") === "1") && (
				<p className="rounded-xl bg-emerald-50 px-4 py-3 text-sm text-emerald-800">Аккаунт создан. Войдите, чтобы открыть профиль.</p>
			)}
			<label className="block text-sm font-medium text-slate-700">
				Электронная почта
				<input className={fieldClass} type="email" name="email" autoComplete="email" required />
			</label>
			<label className="block text-sm font-medium text-slate-700">
				Пароль
				<input className={fieldClass} type="password" name="password" autoComplete="current-password" maxLength={128} required />
			</label>
			{error && <p className="rounded-xl bg-red-50 px-4 py-3 text-sm text-red-700" role="alert">{error}</p>}
			<button className="button w-full" type="submit" disabled={submitting}>{submitting ?  <Loader className={'animate-spin'}/> : "Войти" }</button>
			<p className="text-center text-sm text-slate-500">
				Нет аккаунта? <span className="font-semibold text-violet-700">Зарегистрируйтесь</span>
			</p>
		</form>
	);
}
