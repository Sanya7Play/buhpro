import type { NextConfig } from "next";

const nextConfig: NextConfig = {
	/* config options here */
	outputFileTracingIncludes: {
		"/api/**/*": ["./cert/cert.pem", "./cert/server_encryption_public.pem"],
	},
	turbopack: {
		root: process.cwd(),
	},
};

export default nextConfig;
