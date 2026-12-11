import Header from "@/app/components/header/Header";
import HeroSection from "@/app/components/hero/HeroSection";
import BenefitsSection from "@/app/components/sections/BenefitsSection";
import EcosystemSection from "@/app/components/sections/EcosystemSection";
import FeatureSection from "@/app/components/sections/FeatureSection";
import RoadmapSection from "@/app/components/sections/RoadmapSection";
import HowItWorksSection from "@/app/components/sections/HowItWorksSection";
import PricingSection from "@/app/components/sections/PricingSection";
import FaqSection from "@/app/components/sections/FaqSection";
import CtaSection from "@/app/components/sections/CtaSection";
import Footer from "@/app/components/footer/Footer";

export default function Home() {
	return (
		<>
			<Header />
			<main id="top" className="overflow-hidden">
				<HeroSection />
				<BenefitsSection />
				<EcosystemSection />
				<FeatureSection />
				<RoadmapSection />
				<HowItWorksSection />
				<PricingSection />
				<FaqSection />
				<CtaSection />
			</main>
			<Footer />
		</>
	);
}
