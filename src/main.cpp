/* main.cpp  --  starts execution
   Copyright (C) 2012-2026 Markus Uhlin. All rights reserved.

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   - Redistributions of source code must retain the above copyright notice,
     this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright notice,
     this list of conditions and the following disclaimer in the documentation
     and/or other materials provided with the distribution.

   - Neither the name of the author nor the names of its contributors may be
     used to endorse or promote products derived from this software without
     specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
   ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS
   BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
   CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
   SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
   CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
   ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
   POSSIBILITY OF SUCH DAMAGE. */

#include "common.h"

#if __OpenBSD__
#include <sys/param.h>
#endif
#if UNIX
#include <sys/resource.h>
#include <sys/time.h>
#endif

#include <openssl/opensslv.h>
#ifndef OPENSSL_VERSION_TEXT
#define OPENSSL_VERSION_TEXT "Unknown"
#endif

#if UNIX
#include <swircpaths.h>
#include <unistd.h> /* geteuid() pledge() */
#endif

#if WIN32
#include <io.h>
#include <process.h> /* _getpid() */
#endif

#include <clocale>
#include <exception>
#include <stdexcept>

#include "assertAPI.h"
#include "crypt.h"
#include "curses-funcs.h"
#include "cursesInit.h"
#include "dataClassify.h"
#include "elapsed-time.hpp"
#include "errHand.h"
#include "i18n.h"
#include "io-loop.h"
#include "irc.h"
#include "libUtils.h"
#include "main.h"
#include "nestHome.h"
#include "network.h"
#include "options.h"
#include "readline.h"
#include "sig.h"
#include "statusbar.h"
#include "strHand.h"
#include "strdup_printf.h"
#include "terminal.h"
#include "titlebar.h"
#include "window.h"

#include "commands/dcc.h"
#include "commands/ftp.h"

#if defined(WIN32) && defined(TOAST_NOTIFICATIONS)
#include "DesktopNotificationManagerCompat.hpp"
#include "ToastsAPI.hpp"
#endif

#define DUP_OPTION_ERR(opt)	err_quit(_("A duplicate of option -%c found"), opt)
#define PUTCHAR(c)		((void) fputc(c, stdout))
#define PUTS(string)		((void) fputs(string, stdout))

/* Things with external linkage
   ============================ */

chararray_t	g_swircVersion	= "v3.5.9";
chararray_t	g_swircYear	= "2012-2026";
chararray_t	g_swircAuthor	= "Markus Uhlin";
chararray_t	g_swircWebAddr	= "https://www.nifty-networks.net/swirc/";

FILE		*g_dev_null = nullptr;
STRING		 g_progname = const_cast<STRING>("");
STRING		 g_progpath = nullptr;
long int	 g_pid = -1;

time_t		 g_prog_start = 0;
time_t		 g_prog_stop = 0;

int		 g_stderr_fd = -1;
int		 g_stdout_fd = -1;

SETLOCALE_FN	 xsetlocale = nullptr;
SSCANF_FN	 xsscanf = sscanf;
char		 g_locale[200] = { '\0' };

std::vector<std::string> g_join_list;

bool	g_auto_connect		= false;
bool	g_bind_hostname		= false;
bool	g_change_color_defs	= true;
bool	g_connection_password	= false;
bool	g_debug_logging		= false;
bool	g_explicit_config_file	= false;
bool	g_force_tls		= false;
bool	g_icb_mode		= false;
bool	g_ircv3_extensions	= true;
bool	g_sasl_authentication	= true;
bool	g_ssl_verify_peer	= true;

static struct cmdline_opt_values *
cmdline_opts_init(void) noexcept
{
	try {
		struct cmdline_opt_values *opts;

		opts = new cmdline_opt_values();
		return opts;
	} catch (...) {
		err_msg("%s: cannot continue", __func__);
		abort();
	}
}

struct cmdline_opt_values *g_cmdline_opts = cmdline_opts_init();

/* Things with internal linkage
   ============================ */

static stringarray_t SoftwareDisclaimer = {
  "THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS\n",
  "\"AS IS\" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT\n",
  "LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR\n",
  "A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT\n",
  "HOLDERS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,\n",
  "INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,\n",
  "BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS\n",
  "OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND\n",
  "ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR\n",
  "TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE\n",
  "USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH\n",
  "DAMAGE.\n",
};

static stringarray_t OptionDesc = {
  N_("\nOptions:\n\n"),
  N_("    -4                   Use IPv4 addresses only\n"),
  N_("    -6                   Use IPv6 addresses only\n"),
  N_("    -?, --help           Output help\n"),
  N_("    -B <password>        BitlBee identification password\n"),
  N_("    -C                   Do not change color definitions\n"),
  N_("    -P                   Permanently disable SASL authentication\n"),
  N_("    -R                   Disable TLS/SSL peer verification\n"),
  N_("    -S                   Force TLS\n"),
#if OUTPUT_INTERNAL_OPTIONS
  "    -T                   Internal option. Windows: Invoked when\n",
  "                         launched by a toast.\n",
#endif
  N_("    -W <password>        Equal effect as flag 'p' but non-interactive\n"),
  N_("    -X                   Disable all IRCv3 extensions\n"),
  N_("    -c <server[:port]>   Connect to IRC server\n"),
  N_("    -d                   Debug logging\n"),
  N_("    -h <hostname>        Sets the bind host\n"),
  N_("    -i                   Turn on Internet Citizen's Band mode\n"),
  N_("    -j <join>            A comma-separated list of channels to join\n"),
  N_("    -n <nickname>        Online nickname\n"),
  N_("    -p                   Query for server password (for private servers)\n"),
  N_("    -r <rl name>         Your real name\n"),
  N_("    -u <username>        Your username\n"),
  N_("    -v, --version        Output Swirc version\n"),
  N_("    -x <config>          Config file\n"),
};

static void
set_prog_start_time()
{
	g_prog_start = time(nullptr);
}

static void
set_prog_stop_time()
{
	g_prog_stop = time(nullptr);
}

static void
deal_with_setlocale()
{
#ifdef setlocale
#undef setlocale
#endif
	xsetlocale = setlocale;

	if (sw_strcpy(g_locale, xsetlocale(LC_ALL, ""), ARRAY_SIZE(g_locale)) ==
	    0) {
#ifdef HAVE_LIBINTL_SETLOCALE
		xsetlocale = libintl_setlocale;

		if (xsetlocale(LC_ALL, g_locale) == nullptr) {
			err_quit("error setting character encoding '%s' for "
			    "libintl", g_locale);
		}
#else
		debug("set locale ok");
#endif
	}

	xsetlocale = setlocale;
}

#if defined(HAVE_LIBINTL_H) && defined(WIN32)
static void
W32_have_libintl()
{
	char *cp, *pgm, *str;

	cp = pgm = str = nullptr;

	if (_get_pgmptr(&pgm) == 0 && pgm != nullptr &&
	    !strings_match(pgm, "") &&
	    !strings_match(&pgm[strspn(pgm, " \t")], "")) {
		str = sw_strdup(pgm);
		if ((cp = strcasestr(str, "\\swirc.exe")) == nullptr)
			err_quit("renamed executable");
		*cp = '\0';
		g_progpath = sw_strdup(str);
		while ((cp = strchr(str, SLASH_CHAR)) != nullptr)
			*cp = '/';
	}
	if (bindtextdomain("swirc", (str ? str : "")) == nullptr)
		err_sys("bindtextdomain");
	if (str)
		g_ca_file = strdup_printf("%s/%s", str, PEM_FILE);
	else
		g_ca_file = sw_strdup(PEM_FILE);
	free(str);
	if (pgm)
		debug("_get_pgmptr: \"%s\"", pgm);
}
#endif

static void
swirc_terminate()
{
	err_msg("%s", _("Unhandled exception!"));
	abort();
}

/**
 * View Swirc version
 */
static void
view_version()
{
	STRING MessageVersion;

	MessageVersion = strdup_printf("Swirc %s\nCopyright (C) %s %s. "
	    "All rights reserved.\n%s %s\n",
	    g_swircVersion, g_swircYear, g_swircAuthor,
	    __DATE__, __TIME__);
	PUTS(MessageVersion);
	free(MessageVersion);

	write_to_stream(stdout, "--\n");
	write_to_stream(stdout, "Curses version: %s\n", curses_version());
	write_to_stream(stdout, "TLS library:    %s\n", OPENSSL_VERSION_TEXT);

	while (true) {
		char	answer[100] = { '\0' };
		int	c;

		PUTS("Output disclaimer? [y/N]: ");
		(void) fflush(stdout);

		if (fgets(answer, sizeof answer - 1, stdin) == nullptr) {
			err_sys("%s: fgets", __func__);
		} else if (strchr(answer, '\n') == nullptr) {
			/*
			 * input too big
			 */

			while (c = getchar(), c != '\n' &&
			    (c != EOF || !end_of_file(stdin)))
				/* discard */;
		} else if (strings_match(trim(answer), "y") ||
		    strings_match(answer, "Y")) {
			for (const char **ppcc = &SoftwareDisclaimer[0];
			    ppcc < &SoftwareDisclaimer[ARRAY_SIZE(SoftwareDisclaimer)];
			    ppcc++)
				PUTS(*ppcc);
			break;
		} else if (strings_match(answer, "") ||
		    strings_match(answer, "n") ||
		    strings_match(answer, "N")) {
			break;
		} else {
			continue;
		}
	}
}

/**
 * Print help
 */
static void
print_help(CSTRING exe)
{
	STRING MessageUsage;

	MessageUsage = strdup_printf(_("Usage: %s [OPTION] ...\n"), exe);
	PUTS(MessageUsage);
	free(MessageUsage);

	for (const char **ppcc = &OptionDesc[0];
	    ppcc < &OptionDesc[ARRAY_SIZE(OptionDesc)];
	    ppcc++)
		PUTS(_(*ppcc));
}

static bool
check_passwd_limits(CSTRING p_passwd, std::string &p_err_reason)
{
	constexpr size_t	MINPASS = 1;
	constexpr size_t	MAXPASS = 120;
	size_t			len;

	if (p_passwd == nullptr || strings_match(p_passwd, "")) {
		p_err_reason.assign("no password");
		return false;
	} else if (!is_printable(p_passwd)) {
		p_err_reason.assign("contains non-printable chars");
		return false;
	} else if ((len = strlen(p_passwd)) < MINPASS) {
		p_err_reason.assign("too short");
		return false;
	} else if (len > MAXPASS) {
		p_err_reason.assign("too long");
		return false;
	}

	return true;
}

/**
 * Option 'B' (BitlBee identification password)
 */
static void
case_bb_id_pass()
{
	static bool	been_case = false;
	std::string	err_reason("");

	if (been_case)
		DUP_OPTION_ERR('B');
	if (!check_passwd_limits(g_option_arg, err_reason))
		err_quit("%s: error: %s", __func__, err_reason.c_str());
	g_cmdline_opts->bb_id_pass = sw_strdup(g_option_arg);
	been_case = true;
}

/**
 * Command line option -T. The option is automatically invoked when
 * launched by a toast.
 */
static void
case_launched_by_toast_hook()
{
	debug("case_launched_by_toast_hook() called");
}

/**
 * -c <server[:port]>
 */
static void
case_connect()
{
	CSTRING			token[2];
	auto			last = const_cast<STRING>("");
	constexpr size_t	MAXARG = 300;
	static bool		been_case = false;

	if (been_case) {
		DUP_OPTION_ERR('c');
	} else if (g_option_arg == nullptr) {
		sw_assert_not_reached();
	} else if (xstrnlen(g_option_arg, MAXARG + 1) > MAXARG) {
		err_quit("%s: error: too long connect string: max = "
		    PRINT_SIZE, __func__, MAXARG);
	} else if (!is_printable(g_option_arg)) {
		err_quit("%s: error: arg contains non-printable chars",
		    __func__);
	}

	token[0] = strtok_r(g_option_arg, ":", &last);
	sw_assert(token[0] != nullptr);
	g_cmdline_opts->server = sw_strdup(token[0]);

	if ((token[1] = strtok_r(nullptr, ":", &last)) == nullptr)
		g_cmdline_opts->port = sw_strdup("6667");
	else {
		REASON errout;

		if (!is_valid_portnum(token[1], &errout)) {
			err_quit("%s: error: invalid port number: %s: %s",
			    __func__, token[1], &errout.buf[0]);
		}

		g_cmdline_opts->port = sw_strdup(token[1]);
	}

	g_auto_connect = been_case = true;
}

/**
 * -h <hostname>
 */
static void
case_hostname()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('h');
	else if (!is_valid_hostname(g_option_arg))
		err_quit("invalid hostname: %s", g_option_arg);

	g_cmdline_opts->hostname = sw_strdup(g_option_arg);
	g_bind_hostname = been_case = true;
}

/**
 * Option -i
 */
static void
case_icb()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('i');

	g_icb_mode = been_case = true;
}

static void
case_join()
{
	auto		 last = const_cast<char *>("");
	char		*cp;
	static bool	 been_case = false;

	if (been_case)
		DUP_OPTION_ERR('j');

	for (cp = g_option_arg;; cp = nullptr) {
		const char *token;

		if ((token = strtok_r(cp, ",", &last)) == nullptr) {
			break;
		} else if (strpbrk(token, g_forbidden_chan_name_chars) !=
		    nullptr) {
			err_quit("%s", _("forbidden channel name characters"));
		} else {
#if defined(__cplusplus) && __cplusplus >= 201103L
			g_join_list.emplace_back(token);
#else
			g_join_list.push_back(token);
#endif
		}
	}

	been_case = true;
}

/**
 * -n <nickname>
 */
static void
case_nickname()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('n');
	else if (!is_valid_nickname(g_option_arg)) {
		err_quit("%s: error: invalid nickname: %s", __func__,
		    g_option_arg);
	}

	g_cmdline_opts->nickname = sw_strdup(g_option_arg);
	been_case = true;
}

/**
 * Option 'p' and 'W'
 */
static void
case_password(const bool interactive)
{
	static bool	been_case = false;
	std::string	err_reason("");

	if (been_case)
		DUP_OPTION_ERR(interactive ? 'p' : 'W');
	if (!interactive) {
		if (!check_passwd_limits(g_option_arg, err_reason))
			err_quit("%s: error: %s", __func__, err_reason.c_str());
		g_cmdline_opts->passwd = sw_strdup(g_option_arg);
	}

	g_connection_password = been_case = true;
}

/**
 * -r <rl name>
 */
static void
case_rl_name()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('r');
	else if (!is_valid_real_name(g_option_arg)) {
		err_quit("%s: error: invalid real name: %s", __func__,
		    g_option_arg);
	}

	g_cmdline_opts->rl_name = sw_strdup(g_option_arg);
	been_case = true;
}

/**
 * -u <username>
 */
static void
case_username()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('u');
	else if (!is_valid_username(g_option_arg)) {
		err_quit("%s: error: invalid username: %s", __func__,
		    g_option_arg);
	}

	g_cmdline_opts->username = sw_strdup(g_option_arg);
	been_case = true;
}

/**
 * -x <config>
 */
static void
case_config()
{
	static bool been_case = false;

	if (been_case)
		DUP_OPTION_ERR('x');

	g_cmdline_opts->config_file = sw_strdup(g_option_arg);
	g_explicit_config_file = been_case = true;
}

/**
 * Process options
 */
static void
process_options(int argc, char *argv[], const char *optstring)
{
	int	opt;

	while ((opt = options(argc, argv, optstring)) != EOF) {
		switch (opt) {
		case '4':
			net_set_sock_addr_family_ipv4();
			break;
		case '6':
			net_set_sock_addr_family_ipv6();
			break;
		case 'B':
			case_bb_id_pass();
			break;
		case 'C':
			g_change_color_defs = false;
			break;
		case 'P':
			g_sasl_authentication = false;
			break;
		case 'R':
			g_ssl_verify_peer = false;
			break;
		case 'S':
			g_force_tls = true;
			break;
		case 'T':
			case_launched_by_toast_hook();
			break;
		case 'W':
			case_password(false);
			break;
		case 'X':
			g_ircv3_extensions = false;
			break;
		case 'c':
			case_connect();
			break;
		case 'd':
			g_debug_logging = true;
			break;
		case 'h':
			case_hostname();
			break;
		case 'i':
			case_icb();
			break;
		case 'j':
			case_join();
			break;
		case 'n':
			case_nickname();
			break;
		case 'p':
			case_password(true);
			break;
		case 'r':
			case_rl_name();
			break;
		case 'u':
			case_username();
			break;
		case 'x':
			case_config();
			break;
		case UNRECOGNIZED_OPTION:
			err_msg(_("%s: -%c: unrecognized option"), argv[0],
			    g_option_save);
			print_help(argv[0]);
			exit(EXIT_FAILURE);
		case OPTION_ARG_MISSING:
			err_msg(_("%s: -%c: option argument missing"), argv[0],
			    g_option_save);
#if defined(__cplusplus) && __cplusplus >= 201703L
			[[fallthrough]];
#endif
			/* FALLTHROUGH */
		default:
			print_help(argv[0]);
			exit(EXIT_FAILURE);
		}
	}
}

static unsigned int
get_seed()
{
#if defined(UNIX)
	struct timeval tv = { 0 };

	errno = 0;

	if (gettimeofday(&tv, nullptr) != 0)
		err_dump("%s", "get_seed: gettimeofday");

	return (getpid() ^ tv.tv_sec ^ tv.tv_usec);
#elif defined(WIN32)
	SYSTEMTIME st = { 0 };

	GetLocalTime(&st);

	return (_getpid() ^ st.wSecond ^ st.wMilliseconds);
#endif
}

#if defined(UNIX) && defined(NDEBUG)
static void
forbid_core_dumps()
{
	struct rlimit rlim = { 0 };

	if (getrlimit(RLIMIT_CORE, &rlim) == 0) {
		rlim.rlim_cur = 0;
		rlim.rlim_max = 0;
		if (setrlimit(RLIMIT_CORE, &rlim) == 0)
			debug("Core dumps are now forbidden");
	}
}
#endif

#if defined(WIN32) && defined(TOAST_NOTIFICATIONS)
static void
toast_notifications_init()
{
	const wchar_t	aumid[] = L"SwircDevelopmentTeam.Swirc";
	const GUID	clsid = __uuidof(NotificationActivator);

	/*
	 * Initializes the COM library for use by the calling thread
	 */
	(void) CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	/*
	 * Register AUMID and COM server (for Desktop Bridge apps, this no-ops)
	 */
	if (DesktopNotificationManagerCompat::RegisterAumidAndComServer(aumid,
	    clsid) != S_OK)
		err_log(0, "Failed to register AUMID and COM server");

	/*
	 * Register COM activator
	 */
	if (DesktopNotificationManagerCompat::RegisterActivator() != S_OK)
		err_log(0, "Failed to register COM activator");
}
#endif

#if defined(OpenBSD) && OpenBSD >= 201811
static void
unveil_doit()
{
	struct whitelist_tag {
		const char	*path;
		const char	*permissions;
	} whitelist[] = {
		{ "/etc/ssl/cert.pem", "r" },
		{ LC_MSGS_DE, "r" },
		{ LC_MSGS_FI, "r" },
		{ LC_MSGS_FR, "r" },
		{ LC_MSGS_SV, "r" },
	};

	if (unveil(g_home_dir, "rwc") == -1)
		err_sys("unveil");

	for (struct whitelist_tag *wl_p = addrof(whitelist[0]);
	    wl_p < &whitelist[ARRAY_SIZE(whitelist)];
	    wl_p++) {
		errno = 0;

		if (unveil(wl_p->path, wl_p->permissions) == -1 &&
		    errno != ENOENT) {
			err_sys("unveil(%s, %s)", wl_p->path,
			    wl_p->permissions);
		}
	}

	if (dcc::want_unveil_uploads()) {
		if (unveil(dcc::get_upload_dir(), "r") == -1)
			err_sys("unveil");
	}
	if (ftp::want_unveil_uploads()) {
		if (unveil(ftp::get_upload_dir(), "r") == -1)
			err_sys("unveil");
	}
}
#endif

static void
set_global_program_name(char *arg)
{
	static char *cp;

	if ((cp = strrchr(arg, SLASH_CHAR)) == nullptr)
		g_progname = arg;
	else
		g_progname = cp + 1;
}

static void
set_global_process_id()
{
#if defined(UNIX)
	sw_static_assert(sizeof(pid_t) <= sizeof(long int),
	    "pid type unexpectedly large");

	g_pid = getpid();
#elif defined(WIN32)
	g_pid = _getpid();
#endif
}

static void
open_dev_null()
{
	if ((g_dev_null = xfopen(DEV_NULL, "w")) == nullptr)
		debug("dev null error");
}

static void
close_dev_null()
{
	if (isValid(g_dev_null)) {
		if (fclose(g_dev_null) != 0)
			err_ret("fclose");
		else
			g_dev_null = nullptr;
	}
}

static void
output_run_time()
{
	try {
		elapsed_time et(g_prog_start, g_prog_stop);

#if defined(_WIN32) && defined(ENABLE_VIRTUAL_TERMINAL_PROCESSING)
		if (!VirtualTerminalProcessing())
			throw std::runtime_error("VTP error");
#endif

		write_to_stream(stdout, "(%s)\n", et.get_uptime_decorated());
	} catch (const std::exception &e) {
		err_ret("%s", e.what());
	}
}

/**
 * Starts execution
 */
int
main(int argc, char *argv[])
{
#if defined(OpenBSD) && OpenBSD <= 202504
	extern char *malloc_options;

	malloc_options = const_cast<char *>("S");
#endif
#ifdef HAVE_BCI
	xsscanf = sscanf_s;
#endif

	set_global_program_name(argv[0]);
	set_global_process_id();
	deal_with_setlocale();

#ifdef HAVE_LIBINTL_H
#if defined(UNIX)
	if (bindtextdomain("swirc", SWIRC_BTD_PATH) == nullptr) {
		err_ret("bindtextdomain");
		return EXIT_FAILURE;
	}
#elif defined(WIN32)
	W32_have_libintl();
#endif

	(void) bind_textdomain_codeset("swirc", "UTF-8");

	if (textdomain("swirc") == nullptr) {
		err_ret("textdomain");
		return EXIT_FAILURE;
	}
#endif

	if (!sighand_init()) {
		err_msg("%s", _("fatal: failed to initialize signal handling"));
		return EXIT_FAILURE;
	}

	(void) std::set_terminate(swirc_terminate);

	if (argc == 2) {
		if (strncmp(argv[1], "-v", 3) == 0 ||
		    strncmp(argv[1], "-version", 9) == 0 ||
		    strncmp(argv[1], "--version", 10) == 0) {
			view_version();
			return EXIT_SUCCESS;
		} else if (strncmp(argv[1], "-?", 3) == 0 ||
		    strncmp(argv[1], "-help", 6) == 0 ||
		    strncmp(argv[1], "--help", 7) == 0) {
			print_help(argv[0]);
			return EXIT_SUCCESS;
		}
	}

#if UNIX
	if (geteuid() == 0) {
		err_msg("%s", _("fatal: running the program with root "
		    "privileges is forbidden"));
		return EXIT_FAILURE;
	}
#endif

	process_options(argc, argv, "46B:CPRSTW:Xc:dh:ij:n:pr:u:x:");

	set_prog_start_time();
	srand(get_seed());

#if TEST_XWCWIDTH
#pragma message("warning: test included (not to be used in production)")
	(void) xwcwidth(L'\0', 7357);
#endif

	term_init();
	nestHome_init();
	open_dev_null();

	if (curses_init() != OK) {
		err_msg("%s", _("Initialization of the Curses library not "
		    "possible"));
		return EXIT_FAILURE;
	}

	titlebar_init();
	statusbar_init();
	windowSystem_init();
	readline_init();
	net_ssl_init();
	ftp_init();

#if defined(UNIX) && defined(NDEBUG)
	forbid_core_dumps();
#else
#pragma message("Omitted code to forbid core dumps")
#endif

#if defined(WIN32) && defined(TOAST_NOTIFICATIONS)
	toast_notifications_init();
#endif

#if defined(OpenBSD) && OpenBSD >= 201811
	unveil_doit();
#endif

#if defined(OpenBSD) && OpenBSD >= 201605
	if (pledge("cpath rpath wpath dns getpw inet stdio tty", nullptr) ==
	    -1) {
		err_ret("pledge");
		return EXIT_FAILURE;
	}
#endif

	try {
		enter_io_loop();
	} catch (const std::exception &e) {
		err_msg("enter_io_loop: %s", e.what());
		return EXIT_FAILURE;
	}

	free_and_null(&g_progpath);

	/*
	 * Reverse order...
	 */
	dcc_deinit();
	ftp_deinit();
	net_ssl_deinit();
#ifdef WIN32
	winsock_deinit();
#endif
	readline_deinit();
	windowSystem_deinit();
	statusbar_deinit();
	titlebar_deinit();
	escape_curses();
	nestHome_deinit();
	term_deinit();

	close_dev_null();
	cmdline_options_destroy();
	set_prog_stop_time();
	output_run_time();

	puts("- Exit Success! -");
	return (EXIT_SUCCESS);
}

/**
 * Get locale info
 */
struct locale_info *
get_locale_info(int category)
{
	auto		 last = const_cast<char *>("");
	auto		 li = new locale_info();
	char		 buf[200] = { '\0' };
	const char	*tok;

	if (sw_strcpy(buf, xsetlocale(category, nullptr), ARRAY_SIZE(buf)) != 0)
		return (li);
	if ((tok = strtok_r(buf, ".", &last)) != nullptr)
		li->lang_and_territory = sw_strdup(tok);
	if ((tok = strtok_r(nullptr, ".", &last)) != nullptr)
		li->codeset = sw_strdup(tok);
	return (li);
}

locale_info::~locale_info()
{
	free(this->lang_and_territory);
	free(this->codeset);
}

/*
 * Copy assignment operator
 */
locale_info &locale_info::operator=(const locale_info &obj)
{
	if (&obj == this)
		return *this;
	if (obj.lang_and_territory)
		this->lang_and_territory = sw_strdup(obj.lang_and_territory);
	if (obj.codeset)
		this->codeset = sw_strdup(obj.codeset);
	return *this;
}

/*
 * Copy constructor
 */
locale_info::locale_info(const locale_info &obj)
    : lang_and_territory(nullptr)
    , codeset(nullptr)
{
	if (obj.lang_and_territory)
		this->lang_and_territory = sw_strdup(obj.lang_and_territory);
	if (obj.codeset)
		this->codeset = sw_strdup(obj.codeset);
}

/*
 * Move assignment operator
 */
locale_info &
locale_info::operator=(locale_info &&obj) noexcept
{
	if (&obj == this)
		return *this;

	free(this->lang_and_territory);
	free(this->codeset);

	this->lang_and_territory = obj.lang_and_territory;
	this->codeset = obj.codeset;

	obj.lang_and_territory = nullptr;
	obj.codeset = nullptr;

	return *this;
}

/*
 * Move constructor
 */
locale_info::locale_info(locale_info &&obj) noexcept
    : lang_and_territory(obj.lang_and_territory)
    , codeset(obj.codeset)
{
	obj.lang_and_territory = nullptr;
	obj.codeset = nullptr;
}

/**
 * Free locale info
 */
void
free_locale_info(struct locale_info *li)
{
	delete li;
}

cmdline_opt_values::~cmdline_opt_values()
{
	free(this->server);
	free(this->port);
	if (this->passwd)
		crypt_freezero(this->passwd, strlen(this->passwd));
	free(this->nickname);
	free(this->username);
	free(this->rl_name);
	free(this->hostname);
	free(this->config_file);
	if (this->bb_id_pass)
		crypt_freezero(this->bb_id_pass, strlen(this->bb_id_pass));
}

/*
 * Copy assignment operator
 */
cmdline_opt_values &cmdline_opt_values::operator=(const cmdline_opt_values &obj)
{
	if (&obj == this)
		return *this;

	if (obj.server)
		this->server = sw_strdup(obj.server);
	if (obj.port)
		this->port = sw_strdup(obj.port);
	if (obj.passwd)
		this->passwd = sw_strdup(obj.passwd);
	if (obj.nickname)
		this->nickname = sw_strdup(obj.nickname);
	if (obj.username)
		this->username = sw_strdup(obj.username);
	if (obj.rl_name)
		this->rl_name = sw_strdup(obj.rl_name);
	if (obj.hostname)
		this->hostname = sw_strdup(obj.hostname);
	if (obj.config_file)
		this->config_file = sw_strdup(obj.config_file);
	if (obj.bb_id_pass)
		this->bb_id_pass = sw_strdup(obj.bb_id_pass);

	return *this;
}

/*
 * Copy constructor
 */
cmdline_opt_values::cmdline_opt_values(const cmdline_opt_values &obj)
    : server(nullptr)
    , port(nullptr)
    , passwd(nullptr)
    , nickname(nullptr)
    , username(nullptr)
    , rl_name(nullptr)
    , hostname(nullptr)
    , config_file(nullptr)
    , bb_id_pass(nullptr)
{
	if (obj.server)
		this->server = sw_strdup(obj.server);
	if (obj.port)
		this->port = sw_strdup(obj.port);
	if (obj.passwd)
		this->passwd = sw_strdup(obj.passwd);
	if (obj.nickname)
		this->nickname = sw_strdup(obj.nickname);
	if (obj.username)
		this->username = sw_strdup(obj.username);
	if (obj.rl_name)
		this->rl_name = sw_strdup(obj.rl_name);
	if (obj.hostname)
		this->hostname = sw_strdup(obj.hostname);
	if (obj.config_file)
		this->config_file = sw_strdup(obj.config_file);
	if (obj.bb_id_pass)
		this->bb_id_pass = sw_strdup(obj.bb_id_pass);
}

/*
 * Move assignment operator
 */
cmdline_opt_values &
cmdline_opt_values::operator=(cmdline_opt_values &&obj) noexcept
{
	if (&obj == this)
		return *this;

	free(this->server);
	free(this->port);
	if (this->passwd)
		crypt_freezero(this->passwd, strlen(this->passwd));
	free(this->nickname);
	free(this->username);
	free(this->rl_name);
	free(this->hostname);
	free(this->config_file);
	if (this->bb_id_pass)
		crypt_freezero(this->bb_id_pass, strlen(this->bb_id_pass));

	this->server	  = obj.server;
	this->port	  = obj.port;
	this->passwd	  = obj.passwd;
	this->nickname	  = obj.nickname;
	this->username	  = obj.username;
	this->rl_name	  = obj.rl_name;
	this->hostname	  = obj.hostname;
	this->config_file = obj.config_file;
	this->bb_id_pass  = obj.bb_id_pass;

	obj.server =
	obj.port =
	obj.passwd =
	obj.nickname =
	obj.username =
	obj.rl_name =
	obj.hostname =
	obj.config_file =
	obj.bb_id_pass = nullptr;

	return *this;
}

/*
 * Move constructor
 */
cmdline_opt_values::cmdline_opt_values(cmdline_opt_values &&obj) noexcept
    : server(obj.server)
    , port(obj.port)
    , passwd(obj.passwd)
    , nickname(obj.nickname)
    , username(obj.username)
    , rl_name(obj.rl_name)
    , hostname(obj.hostname)
    , config_file(obj.config_file)
    , bb_id_pass(obj.bb_id_pass)
{
	obj.server =
	obj.port =
	obj.passwd =
	obj.nickname =
	obj.username =
	obj.rl_name =
	obj.hostname =
	obj.config_file =
	obj.bb_id_pass = nullptr;
}

/**
 * Command-line options destroy
 */
void
cmdline_options_destroy(void)
{
	delete g_cmdline_opts;
	g_cmdline_opts = nullptr;
}

void
redir_stderr(void)
{
	const bool is_valid_fd = (g_stderr_fd != -1);

/*
 * The POSIX names are needed for portability reasons
 */
#if WIN32
#pragma warning(disable: 4996)
#endif
	if (is_valid_fd)
		err_log(EBUSY, "%s: valid file descriptor", __func__);
	else if (!isValid(g_dev_null))
		err_log(EFAULT, "%s: dev null not open", __func__);
	else if ((g_stderr_fd = dup(fileno(stderr))) == -1)
		err_sys("%s: dup() error", __func__);
	else if (dup2(fileno(g_dev_null), fileno(stderr)) == -1)
		err_sys("%s: dup2() error", __func__);
	else
		return;
/*
 * Reset warning behavior to its default value
 */
#if WIN32
#pragma warning(default: 4996)
#endif
}

void
restore_stderr(void)
{
	const bool is_valid_fd = (g_stderr_fd != -1);

/*
 * The POSIX names are needed for portability reasons
 */
#if WIN32
#pragma warning(disable: 4996)
#endif
	if (!is_valid_fd)
		err_log(EBADF, "%s", __func__);
	else if (dup2(g_stderr_fd, fileno(stderr)) == -1)
		err_sys("%s: dup2() error", __func__);
	else if (close(g_stderr_fd) != 0)
		err_log(errno, "%s: close() error", __func__);
	else
		g_stderr_fd = -1;
/*
 * Reset warning behavior to its default value
 */
#if WIN32
#pragma warning(default: 4996)
#endif
}
