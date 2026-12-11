import type { Metadata } from "next";
import Link from "next/link";
import RegisterForm from "@/app/components/auth/RegisterForm";
import { ArrowLeft } from "lucide-react";

export const metadata: Metadata = { title: "Регистрация — BuhPro" };

export default function RegisterPage() {
	return <main className="flex flex-1 items-center justify-center bg-slate-50 px-4 py-14"><section className="w-full max-w-lg rounded-3xl border border-slate-200 bg-white p-6 shadow-sm sm:p-9">
		<Link className="inline-flex items-center gap-1 text-sm font-semibold text-violet-700 hover:underline" href="/"><ArrowLeft aria-hidden="true" size={15} /> BuhPro</Link>
		<h1 className="mt-7 text-3xl font-bold tracking-tight text-slate-900">Создать аккаунт</h1>
		<p className="mt-2 mb-7 text-sm text-slate-500">Зарегистрируйтесь, чтобы открыть личный кабинет.</p>
		<RegisterForm />
	</section></main>;
}
