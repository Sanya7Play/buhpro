"use client";

import { useState } from "react";
import Link from "next/link";
import { Menu, X } from "lucide-react";
import { navLinks } from "@/app/components/header/Nav";

export default function MobileNav() {
	const [open, setOpen] = useState(false);

	return (
		<div className="lg:hidden">
			<button
				type="button"
				className="grid size-10 place-items-center rounded-full text-violet-700 transition hover:bg-violet-50 sm:size-12"
				aria-label={open ? "Закрыть меню" : "Открыть меню"}
				aria-expanded={open}
				aria-controls="mobile-nav"
				onClick={() => setOpen((value) => !value)}
			>
				{open ? <X /> : <Menu />}
			</button>
			{open && (
				<nav
					id="mobile-nav"
					aria-label="Мобильная навигация"
					className="absolute inset-x-0 top-full flex flex-col border-b border-slate-200 bg-white px-6 py-4 text-lg shadow-lg"
				>
					{navLinks.map(({ href, label }) => (
						<Link
							key={href}
							href={href}
							className="py-3 text-slate-600 transition hover:text-violet-700"
							onClick={() => setOpen(false)}
						>
							{label}
						</Link>
					))}
				</nav>
			)}
		</div>
	);
}
