import { ArrowUpRight, Plus } from "lucide-react";
import { siteConfig } from "@/lib/site";

const questions = [
	{
		question: "Для кого это приложение?",
		answer: "Для бухгалтеров и специалистов, которым удобно держать рабочие документы и общение с коллегами в одном месте. Найти материал, сохранить полезное, обсудить задачу — для этих повседневных дел здесь есть поиск, быстрый доступ и форум.",
	},
	{
		question: "Сколько стоит подписка?",
		answer: "Первый месяц при оформлении подписки — бесплатно: можно освоиться и попробовать приложение в работе. Со второго месяца — 199 ₽ в месяц.",
	},
	{
		question: "Что можно делать уже сейчас?",
		answer: "Искать документы, сохранять нужное в быстрый доступ и общаться на форуме. Чат с профессионалом, курсы и ИИ-помощник пока в разработке.",
	},
	{
		question: "С чего начать?",
		answer: "Оставьте заявку в форме подписки — откроется письмо на адрес поддержки. Мы ответим и пришлём ссылку на приложение.",
	},
	{
		question: "Что появится дальше?",
		answer: "Готовим чат с профессионалом, курсы по бухгалтерии и работе в 1С и ИИ-помощника. О сроках запуска и условиях доступа расскажем отдельно.",
	},
];

export default function FaqSection() {
	return (
		<section
			className="mx-auto grid w-[min(1216px,calc(100%-3rem))] gap-9 py-20 md:grid-cols-[.65fr_1.35fr] md:gap-16"
			id="faq"
		>
			<div>
				<p className="eyebrow mb-3">ВСЁ ПО ПОРЯДКУ</p>
				<h2 className="text-4xl font-semibold tracking-[-1px]">Есть вопросы?</h2>
				<p className="mt-3 text-base leading-7 text-slate-500">
					О приложении, подписке
					<br />и первых шагах.
				</p>
				<a
					className="mt-5 inline-flex items-center gap-2 text-sm font-medium text-violet-700"
					href={`mailto:${siteConfig.email}`}
				>
					Связаться с поддержкой <ArrowUpRight aria-hidden="true" size={15} />
				</a>
			</div>
			<div className="divide-y divide-[#e9eaf2] border-y border-[#e9eaf2]">
				{questions.map(({ question, answer }, index) => (
					<details className="group py-4" key={question} open={index === 0}>
						<summary className="flex cursor-pointer list-none items-center justify-between gap-4 text-[15px] font-semibold">
							{question}
							<Plus
								aria-hidden="true"
								className="text-violet-700 transition group-open:rotate-45"
								size={18}
							/>
						</summary>
						<p className="mt-3 max-w-2xl text-sm leading-7 text-slate-500">{answer}</p>
					</details>
				))}
			</div>
		</section>
	);
}

