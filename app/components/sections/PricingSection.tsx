import SubscribeForm from "@/app/components/sections/SubscribeForm";
import { Check } from "lucide-react";

const included = [
	"Поиск рабочих документов",
	"Быстрый доступ к сохранённым материалам",
	"Общение с коллегами на форуме",
];

export default function PricingSection() {
	return (
		<section
			className="scroll-mt-20 bg-gradient-to-r from-[#faf8fd] to-[#f8faff] py-16 md:py-20"
			id="plans"
		>
			<div className="mx-auto grid w-[min(1216px,calc(100%-3rem))] gap-7 lg:grid-cols-[1fr_.84fr] lg:gap-12">
				<div className="rounded-[24px] border border-[#e9e4f0] bg-white/80 p-6 sm:p-8">
					<p className="eyebrow mb-3">ПОДПИСКА</p>
					<h2 className="text-4xl leading-tight font-semibold tracking-[-1px]">
						Попробуйте в работе
					</h2>
					<p className="mt-3 max-w-md text-base leading-7 text-slate-500">
						Месяц, чтобы освоиться и посмотреть, как приложение впишется в ваш день.
					</p>
					<div className="my-6 grid grid-cols-2 divide-x divide-[#e9e4f0] rounded-2xl border border-[#e9e4f0] bg-white">
						<div className="p-4">
							<span className="block text-sm text-slate-500">Первый месяц</span>
							<strong className="mt-1 block text-xl font-semibold text-violet-700 sm:text-2xl">
								Бесплатно
							</strong>
						</div>
						<div className="p-4">
							<span className="block text-sm text-slate-500">Далее</span>
							<strong className="mt-1 block text-xl font-semibold sm:text-2xl">
								199 ₽
								<small className="text-sm font-normal text-slate-500">
									{" "}
									/ мес.
								</small>
							</strong>
						</div>
					</div>
					<ul className="space-y-3">
						{included.map((item) => (
							<li
								className="flex items-center gap-2.5 text-sm text-slate-600"
								key={item}
							>
								<span className="grid size-5 place-items-center rounded-full bg-[#e9f3ed] text-sm text-[#638e7a]">
									<Check aria-hidden="true" size={13} strokeWidth={2.5} />
								</span>
								{item}
							</li>
						))}
					</ul>
					<p className="mt-6 border-t border-[#eeeaf3] pt-4 text-[13px] leading-6 text-slate-400">
						Чат с профессионалом, курсы и ИИ-помощник ещё в разработке. Об условиях
						доступа расскажем перед запуском.
					</p>
				</div>
				<div className="rounded-[24px] border border-[#e6dfef] bg-white p-6 shadow-[0_18px_48px_rgba(61,45,86,.08)] sm:p-8">
					<p className="eyebrow mb-2 text-xs">ПОДПИСКА НА ПРИЛОЖЕНИЕ</p>
					<h3 className="text-2xl font-semibold">Начните знакомство</h3>
					<p className="mt-1 text-sm text-slate-500">
						Документы, быстрый доступ и форум коллег.
					</p>
					<div className="my-5 grid grid-cols-2 gap-3 rounded-xl bg-[#f8f6fb] p-4">
						<span className="text-[13px] text-slate-500">
							Первый месяц
							<strong className="mt-1 block text-lg text-violet-700">
								Бесплатно
							</strong>
						</span>
						<span className="border-l border-[#e6dfef] pl-4 text-[13px] text-slate-500">
							Далее
							<strong className="mt-1 block text-lg text-[#242735]">
								199 ₽<small className="font-normal">/мес.</small>
							</strong>
						</span>
					</div>
					<SubscribeForm />
				</div>
			</div>
		</section>
	);
}
