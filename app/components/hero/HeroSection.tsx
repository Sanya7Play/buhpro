import HeroContent from "@/app/components/hero/HeroContent";
import HeroPreview from "@/app/components/hero/HeroPreview";

export default function HeroSection() {
	return (
		<section
			id="about"
			className="mx-auto grid w-[min(1216px,calc(100%-3rem))] gap-8 py-14 md:grid-cols-[1.08fr_1fr] md:items-center md:gap-14 md:py-[72px] md:pb-20"
		>
			<HeroContent />
			<HeroPreview />
		</section>
	);
}
