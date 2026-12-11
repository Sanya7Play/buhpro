import type { Metadata } from "next";
import ProfileView from "@/app/components/auth/ProfileView";

export const metadata: Metadata = { title: "Профиль — BuhPro" };

export default function ProfilePage() {
	return <main className="flex-1"><ProfileView /></main>;
}
