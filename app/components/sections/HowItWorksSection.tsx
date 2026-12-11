const steps = [
	{
		number: "01",
		title: "Оформите подписку",
		text: "Первый месяц — бесплатно. Далее — 199 ₽ в месяц.",
	},
	{ number: "02", title: "Скачайте приложение", text: "Установите его на удобное устройство." },
	{ number: "03", title: "Пользуйтесь каждый день", text: "Документы и форум всегда под рукой." },
];

export default function HowItWorksSection() {
	return (
		<section
			className="mx-auto grid w-[min(1216px,calc(100%-3rem))] gap-8 border-b border-slate-100 py-20 md:grid-cols-[.7fr_1.3fr] md:gap-16"
			id="how-it-works"
		>
			<div>
				<p className="eyebrow mb-3">БЕЗ ЛИШНИХ ШАГОВ</p>
				<h2 className="text-4xl leading-tight font-semibold tracking-[-1px]">
					Освойтесь
					<br />в своём ритме
				</h2>
			</div>
			<ol className="grid gap-7 sm:grid-cols-3">
				{steps.map(({ number, title, text }) => (
					<li className="border-t border-[#e8e2ef] pt-4" key={number}>
						<span className="text-base font-semibold text-violet-700">{number}</span>
						<h3 className="mt-3 text-lg font-semibold">{title}</h3>
						<p className="mt-2 text-sm leading-6 text-slate-500">{text}</p>
					</li>
				))}
			</ol>
		</section>
	);
}
