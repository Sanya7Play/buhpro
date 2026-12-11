"use client";

import { type FormEvent } from "react";
import { ArrowUpRight } from "lucide-react";

const inputClass =
	"mt-1.5 block h-11 w-full rounded-lg border border-[#e3e1e9] bg-white px-3 text-base outline-none placeholder:text-slate-400 focus:border-violet-400 focus:ring-2 focus:ring-violet-100";

/** Переход к регистрации с заполненными именем и почтой. */
export default function SubscribeForm() {
	function handleSubmit(event: FormEvent<HTMLFormElement>) {
		event.preventDefault();
		const data = new FormData(event.currentTarget);
		const email = String(data.get("email") ?? "").trim();
		const name = String(data.get("name") ?? "").trim();
		window.dispatchEvent(
			new CustomEvent("buhpro:open-auth", {
				detail: { mode: "register", email, name },
			}),
		);
	}

	return (
		<form onSubmit={handleSubmit}>
			<label className="mb-3 block text-sm font-medium">
				Электронная почта <span className="text-violet-700">*</span>
				<input
					className={inputClass}
					type="email"
					name="email"
					autoComplete="email"
					placeholder="you@mail.ru"
					required
				/>
			</label>
			<label className="mb-4 block text-sm font-medium">
				Как к вам обращаться{" "}
				<span className="font-normal text-slate-400">необязательно</span>
				<input
					className={inputClass}
					type="text"
					name="name"
					autoComplete="name"
					placeholder="Ваше имя"
				/>
			</label>
			<label className="flex items-start gap-2 text-[13px] leading-6 text-slate-500">
				<input className="mt-1 accent-violet-700" type="checkbox" name="agree" required />
				<span>Первый месяц бесплатно, со второго месяца — 199 ₽ в месяц.</span>
			</label>
			<button className="button mt-4 w-full justify-center rounded-full" type="submit">
				Продолжить <ArrowUpRight aria-hidden="true" size={16} />
			</button>
			<p className="mt-3 text-center text-xs text-slate-500">
				Далее вы создадите аккаунт и сможете войти в профиль.
			</p>
		</form>
	);
}
