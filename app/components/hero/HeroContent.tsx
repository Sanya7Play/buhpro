import { ArrowRight } from "lucide-react";
import Link from "next/link";
import { Button } from "@/components/ui/button";

export default function HeroContent() {
	return (
		<div>
			<p className="eyebrow mb-6 flex items-center gap-2">
				<i className="inline-block size-1.5 rounded-full bg-violet-400" />
				ДЛЯ БУХГАЛТЕРОВ И СПЕЦИАЛИСТОВ
			</p>
			<h1 className="mb-6 text-[clamp(2.6rem,4vw,3.5rem)] leading-[1.12] font-bold tracking-[-0.04em]">
				Работать проще,
				<br />
				когда всё нужное
				<br />
				<em className="text-violet-700 not-italic">рядом.</em>
			</h1>
			<p className="mb-6 max-w-[470px] text-lg leading-[1.8] text-slate-500">
				БухПро объединяет документы и форум для бухгалтеров и специалистов. Находите нужное,
				сохраняйте полезное и обсуждайте вопросы с теми, кто понимает вашу работу.
			</p>
			<div className="my-6 flex items-center gap-3">
				<span className="grid size-[43px] place-items-center rounded-xl border border-[#e9dff7] bg-[#f2ecfc] font-semibold text-violet-700">
					01
				</span>
				<span>
					<b className="block text-lg font-semibold">Первый месяц бесплатно</b>
					<small className="mt-1 block text-base text-slate-500">
						При оформлении подписки. Затем — 199 ₽/мес.
					</small>
				</span>
			</div>
			<div className="mt-7 flex flex-wrap items-center gap-6">
				<Link href="#plans" className="button">
					Попробовать месяц
					<ArrowRight size={18} />
				</Link>
				<Button
					render={<Link href="#ecosystem" />}
					nativeButton={false}
					variant="link"
					className="flex items-center gap-3 text-base text-violet-700 hover:bg-white"
				>
					<span>Что внутри</span>
					<ArrowRight size={15} />
				</Button>
			</div>
			<p className="mt-5 text-sm text-slate-500">
				Меньше поисков. Больше времени на саму работу.
			</p>
		</div>
	);
}
