import Link from "next/link";
import Image from "next/image";

type LogoProps = {
	/** Размер иконки в пикселях */
	size?: number;
};

export default function Logo({ size = 80 }: LogoProps) {
	return (
		<Link
			className="flex items-center gap-3.5 text-lg leading-[1.35] font-medium"
			href="#top"
			aria-label="БухПро — на главную"
		>
			<Image src="/icon.svg" alt="" width={size} height={size} />
			<span className="font-semibold">БухПро</span>
		</Link>
	);
}
