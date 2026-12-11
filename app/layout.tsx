import type { Metadata } from "next";
import "./globals.css";
import { siteConfig } from "@/lib/site";

export const metadata: Metadata = {
	metadataBase: new URL(siteConfig.url),
	title: siteConfig.title,
	description: siteConfig.description,
	alternates: { canonical: "/" },
	openGraph: {
		type: "website",
		locale: "ru_RU",
		url: "/",
		siteName: siteConfig.name,
		title: siteConfig.title,
		description: siteConfig.description,
	},
};

export default function RootLayout({ children }: LayoutProps<"/">) {
	return (
		<html lang="ru" className="h-full font-sans">
			<body className="flex min-h-full flex-col">{children}</body>
		</html>
	);
}
