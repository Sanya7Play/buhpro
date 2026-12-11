import { siteConfig } from "@/lib/site";
import Logo from "@/app/components/header/Logo";

export default function Footer() {
	return (
		<footer className="mx-auto flex min-h-[92px] w-[min(1216px,calc(100%-3rem))] flex-wrap items-center justify-between gap-5 border-t border-slate-100 py-5 text-sm text-slate-500">
			<Logo size={40} />
			<nav className="flex flex-wrap gap-5" aria-label="Навигация в подвале">
				<a className="hover:text-violet-700" href={`mailto:${siteConfig.email}`}>
					Поддержка
				</a>
				<a className="hover:text-violet-700" href="#faq">
					Вопросы и ответы
				</a>
				<a className="hover:text-violet-700" href="#plans">
					Подписка
				</a>
			</nav>
			<small className="text-slate-400">© {new Date().getFullYear()} БухПро</small>
		</footer>
	);
}
