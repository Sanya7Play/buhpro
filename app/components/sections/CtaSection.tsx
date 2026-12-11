import { ArrowUpRight } from "lucide-react";

export default function CtaSection() {
	return (
		<section className="bg-[radial-gradient(ellipse_at_50%_100%,#eee6fa,#f9f8fc_68%)] px-5 py-16 text-center md:py-20">
			<p className="eyebrow">БУХПРО · РАБОТАТЬ ПРОЩЕ</p>
			<h2 className="section-title">
				Всё нужное для работы.
				<br />
				<em>В одном месте.</em>
			</h2>
			<a className="button mt-7" href="#plans">
				Попробовать <ArrowUpRight aria-hidden="true" size={16} />
			</a>
		</section>
	);
}
