const benefits = [
	{ number: "01", title: "Понятный поиск", description: "Находите нужные материалы" },
	{ number: "02", title: "Быстрый доступ", description: "Сохраняйте важное рядом" },
	{ number: "03", title: "Форум коллег", description: "Обсуждайте рабочие вопросы" },
	{ number: "04", title: "Всё в одном месте", description: "Возвращайтесь к своему" },
];

export default function BenefitsSection() {
	return (
		<section className="border-y border-[#eeebf4] bg-gradient-to-r from-[#fdfcfe] via-[#f8f7fd] to-[#fbfcff]">
			<ul className="mx-auto grid w-[min(1216px,calc(100%-3rem))] grid-cols-2 py-4 sm:grid-cols-4">
				{benefits.map(({ number, title, description }) => (
					<li
						key={number}
						className="border-r border-[#eeebf4] px-4 py-3 last:border-0 sm:px-6"
					>
						<span className="text-xs tracking-widest text-violet-400">{number}</span>
						<b className="mt-1 block text-[15px] font-semibold">{title}</b>
						<small className="mt-1 block text-[13px] text-slate-500">
							{description}
						</small>
					</li>
				))}
			</ul>
		</section>
	);
}
