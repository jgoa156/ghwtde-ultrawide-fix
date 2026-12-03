// the log file.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	char g_log_path[MAX_PATH] = {};

	void log_msg(const char *fmt, ...)
	{
		if (g_log_path[0] == 0)
			return;
		FILE *f = nullptr;
		if (fopen_s(&f, g_log_path, "a") != 0 || f == nullptr)
			return;
		SYSTEMTIME st;
		GetLocalTime(&st);
		fprintf(f, "%02d:%02d:%02d ", st.wHour, st.wMinute, st.wSecond);
		va_list a;
		va_start(a, fmt);
		vfprintf(f, fmt, a);
		va_end(a);
		fputc('\n', f);
		fclose(f);
	}
