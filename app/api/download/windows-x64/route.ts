import { cookies } from "next/headers";
import { NextResponse } from "next/server";
import { callBuhProApi, getLatestWindowsRelease, openInstallerStream, streamToWeb } from "@/lib/buhpro-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function GET() {
	const accessToken = (await cookies()).get("buhpro_access")?.value;
	if (!accessToken) return NextResponse.json({ error: "Войдите, чтобы скачать приложение." }, { status: 401 });
	try {
		const session = await callBuhProApi("/api/forum/v1/me", "GET", { accessToken });
		if (session.status !== 200) return NextResponse.json({ error: "Войдите, чтобы скачать приложение." }, { status: 401 });
		const release = await getLatestWindowsRelease();
		if (!release) return NextResponse.json({ error: "Установщик временно недоступен." }, { status: 404 });
		const download = await openInstallerStream(release.downloadPath);
		if (download.status !== 200) {
			download.body.destroy();
			return NextResponse.json({ error: "Установщик временно недоступен." }, { status: 502 });
		}
		const headers = new Headers({
			"Content-Type": "application/octet-stream",
			"Content-Disposition": `attachment; filename="${release.fileName}"`,
			"Cache-Control": "private, no-store",
		});
		const contentLength = download.headers["content-length"];
		if (typeof contentLength === "string") headers.set("Content-Length", contentLength);
		return new Response(streamToWeb(download.body), { status: 200, headers });
	} catch {
		return NextResponse.json({ error: "Сервис загрузки временно недоступен." }, { status: 502 });
	}
}
