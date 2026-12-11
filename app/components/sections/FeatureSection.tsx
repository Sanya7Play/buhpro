import type { ReactNode } from "react";
import { ArrowUpRight, FileText, FolderCheck, MessageCircle } from "lucide-react";

type FeatureCardProps = {
	id?: string;
	label: string;
	title: ReactNode;
	text: string;
	link: { href: string; label: string };
	/** Класс конечного цвета градиента фона карточки */
	gradientTo: string;
	illustration: ReactNode;
};

function FeatureCard({ id, label, title, text, link, gradientTo, illustration }: FeatureCardProps) {
	return (
		<article
			id={id}
			className={`grid min-h-[350px] overflow-hidden rounded-[22px] border border-[#e8e5ef] bg-gradient-to-br from-white p-6 sm:grid-cols-[1.1fr_.9fr] sm:items-center sm:p-8 ${gradientTo}`}
		>
			<div className="relative z-10">
				<span className="text-xs font-semibold tracking-[1.6px] text-[#858b9b]">
					{label}
				</span>
				<h3 className="mt-4 text-[26px] leading-tight font-semibold tracking-[-.5px]">
					{title}
				</h3>
				<p className="mt-3 max-w-[290px] text-sm leading-[1.8] text-slate-500">{text}</p>
				<a
					href={link.href}
					className="mt-5 inline-flex items-center gap-2 text-sm font-medium text-violet-700"
				>
					{link.label} <ArrowUpRight aria-hidden="true" size={15} />
				</a>
			</div>
			<div
				aria-hidden="true"
				className="relative mx-auto mt-8 h-48 w-full max-w-[205px] sm:mt-0"
			>
				{illustration}
			</div>
		</article>
	);
}

function DocumentsIllustration() {
	return (
		<>
			<div className="absolute inset-3 rounded-full bg-[#e6eefa] blur-xl" />
			<div className="absolute top-4 left-6 h-36 w-32 rotate-[-7deg] rounded-xl border border-[#e5e0ef] bg-white p-4 shadow-xl shadow-slate-800/10">
				<span className="grid size-9 place-items-center rounded-lg bg-[#eee7fa] text-lg text-violet-700">
					<FileText aria-hidden="true" size={17} />
				</span>
				<i className="mt-4 block h-1 w-4/5 rounded bg-[#e9e6f0]" />
				<i className="mt-2 block h-1 w-full rounded bg-[#e9e6f0]" />
				<i className="mt-2 block h-1 w-3/4 rounded bg-[#e9e6f0]" />
				<span className="mt-5 block rounded-md bg-[#f3effa] px-2 py-1.5 text-[8px] text-violet-700">
					<FolderCheck aria-hidden="true" className="mr-1 inline" size={10} /> Быстрый доступ
				</span>
			</div>
			<span className="absolute top-10 right-5 grid size-9 place-items-center rounded-xl bg-white text-violet-700 shadow-lg">
				<FolderCheck aria-hidden="true" size={17} />
			</span>
			<span className="absolute right-1 bottom-1 rounded-full border border-white bg-[#e4f0fa] px-3 py-2 text-[9px] text-sky-700 shadow-md">
				Сохранено
			</span>
		</>
	);
}

function MessageBubble({
	initials,
	avatarColor,
	className,
}: {
	initials: string;
	avatarColor: string;
	className: string;
}) {
	return (
		<div
			className={`absolute flex items-center gap-3 rounded-2xl border border-white bg-white p-3 shadow-lg ${className}`}
		>
			<span
				className={`grid size-8 place-items-center rounded-full text-[9px] ${avatarColor}`}
			>
				{initials}
			</span>
			<span>
				<i className="block h-1 w-20 rounded bg-[#ded9e8]" />
				<i className="mt-2 block h-1 w-14 rounded bg-[#eeeaf3]" />
			</span>
		</div>
	);
}

function CommunityIllustration() {
	return (
		<>
			<div className="absolute inset-2 rounded-full bg-[#eee5f8] blur-xl" />
			<MessageBubble
				initials="АК"
				avatarColor="bg-[#f3dfd9] text-[#876a69]"
				className="top-5 left-1"
			/>
			<MessageBubble
				initials="МС"
				avatarColor="bg-[#deedf8] text-[#6686a0]"
				className="right-0 bottom-7"
			/>
			<span className="absolute top-1 right-5 grid size-11 place-items-center rounded-2xl bg-[#e7def7] text-lg text-violet-700 shadow-md">
			<MessageCircle aria-hidden="true" size={20} />
			</span>
		</>
	);
}

export default function FeatureSection() {
	return (
		<section
			id="features"
			className="mx-auto w-[min(1216px,calc(100%-3rem))] scroll-mt-20 pt-20"
		>
			<p className="eyebrow mb-3">УЖЕ В ПРИЛОЖЕНИИ</p>
			<h2 className="text-[34px] font-semibold tracking-[-1px] sm:text-[40px]">
				Чуть проще каждый день
			</h2>
			<p className="mt-2 mb-7 text-lg text-slate-500">
				Когда нужное легко найти, а вопрос есть с кем обсудить.
			</p>
			<div className="grid gap-5 lg:grid-cols-2">
				<FeatureCard
					label="01 / ДОКУМЕНТЫ"
					title={
						<>
							Нужные документы
							<br />
							под рукой
						</>
					}
					text="Сохраните материалы, к которым часто возвращаетесь. В следующий раз они будут в быстром доступе — искать заново не придётся."
					link={{ href: "#how-it-works", label: "Как начать пользоваться" }}
					gradientTo="to-[#f4f7fc]"
					illustration={<DocumentsIllustration />}
				/>
				<FeatureCard
					id="community"
					label="02 / СООБЩЕСТВО"
					title={
						<>
							Коллеги, которые
							<br />
							понимают
						</>
					}
					text="Обсудите задачу с тем, кому она знакома. На форуме можно задать вопрос, обменяться опытом и найти единомышленников."
					link={{ href: "#plans", label: "Попробовать бесплатно" }}
					gradientTo="to-[#f7f3fb]"
					illustration={<CommunityIllustration />}
				/>
			</div>
		</section>
	);
}
