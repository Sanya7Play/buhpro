"use client";

import { Dialog as DialogPrimitive } from "@base-ui/react/dialog";
import Link from "next/link";
import { usePathname, useRouter } from "next/navigation";
import { Suspense, useEffect, useState } from "react";
import {ArrowRight, CircleUser, LogIn, X} from "lucide-react";
import LoginForm from "@/app/components/auth/LoginForm";
import RegisterForm from "@/app/components/auth/RegisterForm";
import { Button } from "@/components/ui/button";

type AuthMode = "login" | "register";

const actionClass =
	"inline-flex h-10 items-center justify-center gap-2 rounded-full border border-violet-700 bg-white px-4 text-sm font-semibold text-violet-700 shadow-none transition hover:-translate-y-0.5 hover:bg-violet-50 sm:h-12 sm:px-6 sm:text-base";

export default function HeaderAccount() {
	const pathname = usePathname();
	const router = useRouter();
	const [authenticated, setAuthenticated] = useState(false);
	const [sessionKnown, setSessionKnown] = useState(false);
	const [open, setOpen] = useState(false);
	const [mode, setMode] = useState<AuthMode>("login");
	const [registered, setRegistered] = useState(false);
	const [registrationName, setRegistrationName] = useState("");
	const [registrationEmail, setRegistrationEmail] = useState("");

	useEffect(() => {
		let mounted = true;
		fetch("/api/auth/session", { cache: "no-store" })
			.then(async (response) => {
				if (!response.ok) {
					if (mounted) {
						setAuthenticated(false);
						setSessionKnown(true);
					}
					return;
				}
				const result = (await response.json()) as { authenticated?: boolean };
				if (mounted) {
					setAuthenticated(result.authenticated === true);
					setSessionKnown(true);
				}
			})
			.catch(() => {
				if (mounted) {
					setAuthenticated(false);
					setSessionKnown(true);
				}
			});
		return () => {
			mounted = false;
		};
	}, [pathname]);

	useEffect(() => {
		function openAuth(event: Event) {
			const detail = (event as CustomEvent<{
				mode: AuthMode;
				name?: string;
				email?: string;
			}>).detail;

			setMode(detail.mode);
			setRegistered(false);
			setRegistrationName(detail.name ?? "");
			setRegistrationEmail(detail.email ?? "");
			setOpen(true);
		}

		window.addEventListener("buhpro:open-auth", openAuth);
		return () => window.removeEventListener("buhpro:open-auth", openAuth);
	}, []);

	function handleLogin() {
		setAuthenticated(true);
		setOpen(false);
		router.refresh();
	}

	function handleRegistration() {
		setRegistered(true);
		setMode("login");
	}

	return (
		<>
			{!sessionKnown ? (
				<button className={actionClass} type="button" disabled aria-busy="true">Проверяем…</button>
			) : authenticated ? (
				<Button render={<Link href="/profile" />} nativeButton={false} className={actionClass}>
					Профиль <CircleUser aria-hidden="true" />
				</Button>
			) : (
				<button className={actionClass} type="button" onClick={() => { setMode("login"); setRegistered(false); setOpen(true); }}>
					Войти <LogIn aria-hidden="true" size={18} />
				</button>
			)}

			<DialogPrimitive.Root open={open} onOpenChange={setOpen}>
				<DialogPrimitive.Portal>
					<DialogPrimitive.Backdrop className="fixed inset-0 z-50 bg-slate-950/45 backdrop-blur-sm data-[open]:animate-in data-[open]:fade-in-0" />
					<DialogPrimitive.Popup className="fixed left-1/2 top-1/2 z-50 w-[calc(100%-2rem)] max-w-md -translate-x-1/2 -translate-y-1/2 rounded-[28px] border border-white/70 bg-white p-6 shadow-2xl shadow-slate-950/20 outline-none sm:p-8">
						<DialogPrimitive.Close className="absolute right-4 top-4 grid size-9 place-items-center rounded-full text-slate-400 transition hover:bg-slate-100 hover:text-slate-800" aria-label="Закрыть">
							<X size={18} />
						</DialogPrimitive.Close>
						<p className="eyebrow">БУХПРО</p>
						<DialogPrimitive.Title className="mt-2 text-2xl font-bold tracking-tight text-slate-900">
							{mode === "login" ? "Рады вас видеть" : "Создать аккаунт"}
						</DialogPrimitive.Title>
						<DialogPrimitive.Description className="mt-1 text-sm text-slate-500">
							{mode === "login" ? "Войдите, чтобы перейти в профиль." : "Зарегистрируйтесь, чтобы пользоваться BuhPro."}
						</DialogPrimitive.Description>
						<div className="mt-6 grid grid-cols-2 rounded-full bg-slate-100 p-1">
							<button className={`rounded-full px-3 py-2 text-sm font-semibold transition ${mode === "login" ? "bg-white text-violet-800 shadow-sm" : "text-slate-500 hover:text-slate-800"}`} type="button" onClick={() => { setMode("login"); setRegistered(false); }}>
								Войти
							</button>
							<button className={`rounded-full px-3 py-2 text-sm font-semibold transition ${mode === "register" ? "bg-white text-violet-800 shadow-sm" : "text-slate-500 hover:text-slate-800"}`} type="button" onClick={() => { setMode("register"); setRegistered(false); }}>
								Регистрация
							</button>
						</div>
						<div className="mt-6">
							{mode === "login" ? (
								<Suspense fallback={<p className="text-sm text-slate-500">Загрузка формы…</p>}>
									<LoginForm onSuccess={handleLogin} registered={registered} />
								</Suspense>
							) : (
				<RegisterForm
					key={`${registrationName}:${registrationEmail}`}
					initialName={registrationName}
					initialEmail={registrationEmail}
					onSuccess={handleRegistration}
				/>
							)}
						</div>
					</DialogPrimitive.Popup>
				</DialogPrimitive.Portal>
			</DialogPrimitive.Root>
		</>
	);
}
