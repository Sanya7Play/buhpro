import Link from "next/link";

export const navLinks = [
	{ href: "#about", label: "О сервисе" },
	{ href: "#features", label: "Возможности" },
	{ href: "#plans", label: "Подписка" },
	{ href: "#faq", label: "Вопросы" },
];

export default function Nav() {
	return (
		<nav
			className="hidden items-center gap-5 text-slate-600 lg:flex xl:gap-8"
			aria-label="Основная навигация"
		>
			{navLinks.map(({ href, label }) => (
				<Link
					key={href}
					className="whitespace-nowrap hover:text-violet-700"
					href={href}
				>
					{label}
				</Link>
			))}
		</nav>
	);
}
