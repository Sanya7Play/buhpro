/**
 * Общие данные сайта.
 * TODO: перед публикацией проверьте адрес сайта — он используется в метаданных, robots.txt и sitemap.xml.
 * Можно переопределить через переменную окружения NEXT_PUBLIC_SITE_URL.
 */
export const siteConfig = {
	name: "БухПро",
	title: "БухПро — рабочее пространство для специалистов",
	description:
		"Документы, профессиональные материалы и сообщество специалистов в одном рабочем пространстве.",
	url: process.env.NEXT_PUBLIC_SITE_URL ?? "https://buhpro.ru",
	email: "hello@buhpro.ru",
};
