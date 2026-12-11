import { ArrowUpRight, BriefcaseBusiness, GraduationCap, Sparkles } from "lucide-react";

const concepts = [
	{
		tag: "БУДУЩИЙ РАЗДЕЛ",
		title: "ИИ-помощник",
		text: "Вопросы по работе — в привычном формате чата. Ещё один способ разобраться, с чего начать.",
		accent: "from-[#ede5fb] to-[#dce9f8]",
		icon: Sparkles,
		sample: "С чего начнём?",
	},
	{
		tag: "БУДУЩИЙ РАЗДЕЛ",
		title: "Чат с профессионалом",
		text: "Для вопросов, в которых важны детали. Обсудите свою ситуацию с профильным специалистом.",
		accent: "from-[#f8e9ed] to-[#e5edf9]",
		icon: BriefcaseBusiness,
		sample: "Разберём вашу ситуацию",
	},
	{
		tag: "БУДУЩИЙ РАЗДЕЛ",
		title: "Курсы и практика",
		text: "Когда хочется освоить новое или освежить знания. Курсы по бухгалтерии и 1С будут рядом.",
		accent: "from-[#e2eff7] to-[#eee7fa]",
		icon: GraduationCap,
		sample: "Знакомство с интерфейсом",
	},
];

export default function RoadmapSection() {
	return (
		<section
			className="mx-auto w-[min(1216px,calc(100%-3rem))] scroll-mt-20 pt-20"
			id="roadmap"
		>
			<div className="flex flex-col justify-between gap-3 sm:flex-row sm:items-start">
				<div>
					<p className="eyebrow mb-3">ПРОСТРАНСТВО, КОТОРОЕ РАСТЁТ</p>
					<h2 className="text-[32px] leading-tight font-semibold tracking-[-1px] sm:text-[40px]">
						Когда хочется разобраться глубже
					</h2>
				</div>
				<span className="mt-2 inline-flex items-center gap-2 text-sm text-[#8c779f]">
					<i className="size-1.5 rounded-full bg-violet-400" /> Добавляем полезное
				</span>
			</div>
			<p className="mt-4 max-w-3xl text-base leading-7 text-slate-500">
				Готовим новые разделы, чтобы за помощью и знаниями можно было обращаться здесь же. В
				том же приложении, с привычной навигацией.
			</p>
			<div className="mt-7 grid gap-4 lg:grid-cols-3">
				{concepts.map((item) => (
					<article
						className="overflow-hidden rounded-[20px] border border-[#eae5f1] bg-gradient-to-br from-white to-[#fefcfe] p-4"
						key={item.title}
					>
						<div className="mb-3 flex justify-between">
							<span className="rounded-full bg-[#f1ebfa] px-3 py-1 text-xs font-medium text-violet-700">
								В разработке
							</span>
							<span className="text-xs tracking-[1px] text-slate-400">
								{item.tag}
							</span>
						</div>
						<div
							aria-hidden="true"
							className={`relative grid h-44 place-items-center overflow-hidden rounded-[15px] bg-gradient-to-br ${item.accent}`}
						>
							<div className="absolute size-40 rounded-full bg-white/30 blur-xl" />
							<div className="relative w-[84%] overflow-hidden rounded-xl border border-white/90 bg-white/90 shadow-[0_14px_35px_rgba(62,54,86,.14)]">
								<div className="flex h-7 items-center gap-1 border-b border-slate-100 px-2">
									<i className="size-1.5 rounded-full bg-rose-200" />
									<i className="size-1.5 rounded-full bg-amber-200" />
									<i className="size-1.5 rounded-full bg-emerald-200" />
									<span className="mx-auto text-[7px] text-slate-400">
										БухПро · макет
									</span>
								</div>
								<div className="flex items-center gap-2 p-3">
									<span className="grid size-8 place-items-center rounded-lg bg-violet-100 text-sm text-violet-700">
										<item.icon aria-hidden="true" size={17} />
									</span>
									<b className="text-[9px]">{item.title}</b>
								</div>
								<div className="mx-3 mb-3 rounded-lg bg-[#f8f7fb] px-3 py-2 text-[8px] text-slate-500">
									{item.sample}
									<ArrowUpRight aria-hidden="true" className="float-right text-violet-700" size={11} />
								</div>
							</div>
						</div>
						<div className="px-2 pt-4 pb-2">
							<h3 className="text-xl font-semibold">{item.title}</h3>
							<p className="mt-2 min-h-12 text-sm leading-6 text-slate-500">
								{item.text}
							</p>
						</div>
					</article>
				))}
			</div>
			<p className="mt-5 text-[13px] leading-6 text-slate-400">
				<span className="mr-2 inline-flex text-violet-500"><Sparkles aria-hidden="true" size={14} /></span>Пока это макеты будущих разделов.
				Возможности ещё недоступны — об условиях доступа расскажем отдельно.
			</p>
		</section>
	);
}
