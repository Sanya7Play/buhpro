import type { Metadata } from "next";
import Link from "next/link";
import { Suspense } from "react";
import LoginForm from "@/app/components/auth/LoginForm";
import { ArrowLeft } from "lucide-react";

export const metadata: Metadata = { title: "Вход — BuhPro" };

export default function LoginPage() {
	return <main className="flex flex-1 items-center justify-center bg-slate-50 px-4 py-14"><section className="w-full max-w-lg rounded-3xl border border-slate-200 bg-white p-6 shadow-sm sm:p-9">
		<Link className="inline-flex items-center gap-1 text-sm font-semibold text-violet-700 hover:underline" href="/"><ArrowLeft aria-hidden="true" size={15} /> BuhPro</Link>
		<h1 className="mt-7 text-3xl font-bold tracking-tight text-slate-900">Войти в аккаунт</h1>
		<p className="mt-2 mb-7 text-sm text-slate-500">После входа откроется профиль и загрузка приложения.</p>
		<Suspense fallback={<p className="text-sm text-slate-500">Загрузка…</p>}><LoginForm /></Suspense>
	</section></main>;
}
