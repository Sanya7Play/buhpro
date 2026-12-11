import { ArrowRight, ArrowUpRight, Check, FileText, FolderOpen, Plus, Search, UsersRound } from "lucide-react";

// Пример документов для декоративного макета интерфейса
const documents = [
	{
		title: "Трудовое право",
		description: "Договоры, отпуска, увольнения",
		color: "bg-[#e9e2fb]",
	},
	{
		title: "Бухгалтерский учёт",
		description: "Учёт, отчётность, документы",
		color: "bg-[#e4eff7]",
	},
	{
		title: "Налоги и отчётность",
		description: "Памятки и актуальные формы",
		color: "bg-[#f7e9ee]",
	},
];

export default function HeroPreview() {
	return (
		<div>
			<p className="mb-1 flex items-center gap-2 text-xs font-semibold tracking-[1.1px] text-[#81768f]">
				<i className="size-1.5 rounded-full bg-violet-400" />
				ВАШЕ РАБОЧЕЕ ПРОСТРАНСТВО
				<span className="ml-auto font-normal tracking-normal text-slate-400">
					Пример интерфейса
				</span>
			</p>
			<div
				aria-hidden="true"
				className="relative mx-auto w-full max-w-[500px] px-3 pt-8 pb-9 md:pt-12"
			>
				<div className="absolute inset-8 rounded-[45%] bg-[radial-gradient(ellipse_at_60%_30%,#dce9fc,transparent_62%),radial-gradient(ellipse_at_65%_72%,#e4d8fa,transparent_65%)]" />
				<div className="relative z-10 overflow-hidden rounded-2xl border border-white bg-white/90 shadow-[0_25px_65px_rgba(87,67,129,0.18)] backdrop-blur">
					<div className="flex h-9 items-center gap-1.5 border-b border-slate-100 bg-white/80 px-3">
						<i className="size-1.5 rounded-full bg-rose-200" />
						<i className="size-1.5 rounded-full bg-amber-200" />
						<i className="size-1.5 rounded-full bg-emerald-200" />
						<span className="mr-auto ml-auto text-[9px] text-slate-400">
							БухПро　
							<Check aria-hidden="true" className="text-emerald-500" size={10} />
						</span>
					</div>
					<div className="flex min-h-[260px] sm:min-h-[300px]">
						<aside className="flex w-11 shrink-0 flex-col items-center gap-4 border-r border-slate-100 bg-white/70 py-3 text-xs text-slate-400">
							<b className="mb-1 text-sm text-violet-700">Б</b>
							<FolderOpen aria-hidden="true" size={14} />
							<span className="rounded-lg bg-violet-100 p-1.5 text-violet-700"><FileText aria-hidden="true" size={14} /></span>
							<UsersRound aria-hidden="true" size={14} />
							<FolderOpen aria-hidden="true" size={14} />
							<span className="mt-auto size-1.5 rounded-full bg-slate-300" />
						</aside>
						<div className="min-w-0 flex-1 p-3.5 sm:p-5">
							<div className="flex items-center justify-between">
								<div>
									<span className="block text-[7px] tracking-[1px] text-slate-400">
										ВАША БИБЛИОТЕКА
									</span>
									<b className="mt-1 block text-sm">Документы</b>
								</div>
								<span className="rounded-md bg-violet-700 px-2.5 py-1.5 text-[8px] text-white">
									<Plus aria-hidden="true" className="mr-0.5 inline" size={9} /> Новый
								</span>
							</div>
							<div className="mt-3 flex items-center gap-1.5 rounded-md border border-slate-100 bg-white px-2 py-1.5 text-[9px] text-slate-400">
								<Search aria-hidden="true" size={11} /> Найти нужный документ
							</div>
							<div className="my-2.5 flex gap-1.5 text-[8px]">
								<b className="rounded bg-violet-100 px-2 py-1 text-violet-700">
									Все
								</b>
								<span className="rounded bg-slate-100 px-2 py-1 text-slate-500">
									Учёт
								</span>
								<span className="rounded bg-slate-100 px-2 py-1 text-slate-500">
									Кадры
								</span>
							</div>
							{documents.map(({ title, description, color }) => (
								<div
									className="flex items-center gap-2 border-t border-slate-100 py-2.5"
									key={title}
								>
									<span
										className={`grid size-7 shrink-0 place-items-center rounded-md text-sm text-violet-700 ${color}`}
									>
										<FileText aria-hidden="true" size={14} />
									</span>
									<span className="min-w-0">
										<b className="block truncate text-[9px]">{title}</b>
										<small className="mt-0.5 block truncate text-[7px] text-slate-400">
											{description}
										</small>
									</span>
									<ArrowUpRight aria-hidden="true" className="ml-auto text-slate-400" size={12} />
								</div>
							))}
							<div className="border-t border-slate-100 pt-2 text-[7px] text-slate-400">
								Недавно обновлено
								<span className="float-right text-violet-700">
									Посмотреть всё <ArrowRight aria-hidden="true" className="inline" size={9} />
								</span>
							</div>
						</div>
					</div>
				</div>
				<div className="absolute top-16 right-0 z-10 rounded-xl border border-white bg-white/95 p-3 shadow-xl shadow-slate-900/10 sm:right-[-5px]">
					<Check aria-hidden="true" className="text-violet-700" size={14} />
					<b className="mt-1.5 block text-[10px]">Всё под рукой</b>
					<small className="mt-1 block text-[8px] text-slate-400">
						Документы и знания
					</small>
				</div>
				<div className="absolute bottom-0 left-0 z-10 rounded-xl border border-white bg-white/95 p-3 shadow-xl shadow-slate-900/10">
					<b className="block text-[10px]">Коллеги рядом</b>
					<small className="mt-1 block text-[8px] text-slate-400">
						Обсудите ваш вопрос
					</small>
				</div>
			</div>
		</div>
	);
}
