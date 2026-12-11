import { ArrowUpRight, BriefcaseBusiness, FileText, GraduationCap, MessageCircle, UsersRound } from "lucide-react";

const sections = [
	{
		title: "Документы",
		sub: "Найти и сохранить",
		state: "Уже доступны",
		color: "bg-[#eee7fa] text-[#8158c1]",
		available: true,
		href: "#features",
	},
	{
		title: "Коллеги",
		sub: "Спросить и поделиться",
		state: "Уже доступны",
		color: "bg-[#eaf3fb] text-[#6897bd]",
		available: true,
		href: "#community",
	},
	{
		title: "Профессионалы",
		sub: "Разобрать свой вопрос",
		state: "В разработке",
		color: "bg-[#f0eafb] text-[#9371bf]",
		href: "#roadmap",
	},
	{
		title: "Курсы",
		sub: "Освоить полезное",
		state: "В разработке",
		color: "bg-[#f1edfc] text-[#9181ca]",
		href: "#roadmap",
	},
];

const icons = [FileText, UsersRound, BriefcaseBusiness, GraduationCap];
const sectionCards = sections.map((item, index) => ({ ...item, icon: icons[index] }));

export default function EcosystemSection() {
	return (
		<section
			className="scroll-mt-4 border-y border-[#eeebf4] bg-gradient-to-r from-[#fdfcfe] via-[#f8f7fd] to-[#fbfcff] py-9"
			id="ecosystem"
		>
			<div className="mx-auto w-[min(1216px,calc(100%-3rem))]">
				<div className="mb-7 flex flex-col justify-between gap-3 sm:flex-row sm:items-end">
					<div>
						<p className="eyebrow mb-2 text-xs tracking-[1.9px]">
							ДЛЯ РАБОТЫ И ОБЩЕНИЯ
						</p>
						<h2 className="text-[30px] font-semibold tracking-tight sm:text-4xl">
							Нужное — в одном месте.
						</h2>
					</div>
					<p className="text-sm leading-7 text-[#82788f]">
						Документы и коллеги уже рядом.
						<br />
						Постепенно добавляем помощь и обучение.
					</p>
				</div>
				<div className="grid overflow-hidden rounded-[18px] border border-[#eae4f3] bg-white/75 sm:grid-cols-2 lg:grid-cols-4">
					{sectionCards.map((item) => {
						return (
						<a
							href={item.href}
							className="group flex items-start gap-3 border-b border-[#eee9f5] p-4 transition hover:bg-[#f1ebfb] sm:p-5 lg:border-r lg:border-b-0 lg:last:border-r-0"
							key={item.title}
						>
							<span
								className={`grid size-10 shrink-0 place-items-center rounded-xl ${item.color}`}
							>
								<item.icon aria-hidden="true" size={19} strokeWidth={1.8} />
							</span>
							<span className="min-w-0">
								<b className="block text-base font-semibold">{item.title}</b>
								<span className="mt-1 block text-[13px] text-[#8b8397]">
									{item.sub}
								</span>
								<small
									className={`mt-3 flex items-center gap-1.5 text-xs ${item.available ? "text-[#6f948f]" : "text-[#8c779f]"}`}
								>
									<i className="size-1 rounded-full bg-current" />
									{item.state}
								</small>
							</span>
							<ArrowUpRight aria-hidden="true" className="ml-auto text-[#bfacd3] transition group-hover:translate-x-0.5" size={15} />
						</a>
						);
					})}
				</div>
				<p className="mt-5 flex items-center justify-center gap-2 text-center text-[13px] text-[#9b8ba7]">
					<MessageCircle aria-hidden="true" className="text-[#b098cc]" size={17} /> Найти документ, обсудить
					задачу, научиться новому — в знакомом пространстве.
				</p>
			</div>
		</section>
	);
}
