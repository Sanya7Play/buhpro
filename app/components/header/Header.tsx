import Logo from "@/app/components/header/Logo";
import Nav from "@/app/components/header/Nav";
import MobileNav from "@/app/components/header/MobileNav";
import HeaderAccount from "@/app/components/header/HeaderAccount";

export default function Header() {
	return (
		<header className="sticky top-0 z-20 border-b border-slate-200 bg-white/90 backdrop-blur-xl">
			<div className="mx-auto flex h-22 w-[min(1216px,calc(100%-3rem))] items-center justify-between gap-6">
				<Logo />
				<Nav />
				<div className="flex items-center gap-3">
					<HeaderAccount />
					<MobileNav />
				</div>
			</div>
		</header>
	);
}
