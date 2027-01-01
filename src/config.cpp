/* User configuration
   Copyright (C) 2012-2027 Markus Uhlin. All rights reserved.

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

#if UNIX
#include <sys/mman.h>
#endif
#if __OpenBSD__
#include <sys/param.h>
#endif

#include "config.h"
#include "errHand.h"
#include "interpreter.h"
#include "libUtils.h"
#include "log.h"
#include "main.h"
#include "nestHome.h"
#include "printtext.h"
#include "readline.h"
#include "spell.h"
#include "strHand.h"
#include "theme.h"

#include <string>

#ifdef HAVE_LIBIDN
#include <idn-free.h>
#include <stringprep.h>
#else
#pragma message("No GNU libidn")
#endif

#include "commands/ftp.h"
#include "commands/sasl.h"

#define ENTRY_FOREACH()\
	for (PCONF_HTBL_ENTRY *entry_p = &hash_table[0];\
	    entry_p < &hash_table[ARRAY_SIZE(hash_table)];\
	    entry_p++)
#define FOREACH_CDV()\
	for (struct tagConfDefValues *cdv_p = &ConfDefValues[0];\
	    cdv_p < &ConfDefValues[ARRAY_SIZE(ConfDefValues)];\
	    cdv_p++)

#define hash(str) hash_pjw_g(str, false, ARRAY_SIZE(hash_table))

/* Objects with internal linkage
   ============================= */

static PCONF_HTBL_ENTRY hash_table[300] = { nullptr };

static size_t longest_set_count = 0;

static struct tagConfDefValues {
	const char		*setting_name;
	enum setting_type	 type;
	short int		 padding;
	const char		*value;
} ConfDefValues[] = {
	{ "nickname",                  TYPE_STRING,  2, "" },
	{ "nickname_aliases",          TYPE_STRING,  1, "" },
	{ "alt_nick",                  TYPE_STRING,  2, "" },
	{ "username",                  TYPE_STRING,  2, "" },
	{ "real_name",                 TYPE_STRING,  2, "" },

	{ "ctcp_reply",                TYPE_BOOLEAN, 2, "yes" },
	{ "ctcp_userinfo",             TYPE_STRING,  2, "No info set" },

	{ "dcc",                       TYPE_BOOLEAN, 3, "yes" },
	{ "dcc_cipher_suite",          TYPE_STRING,  1, "compat" },
	{ "dcc_own_ip",                TYPE_STRING,  2, "" },
	{ "dcc_port",                  TYPE_INTEGER, 2, "8080" },
	{ "dcc_upload_dir",            TYPE_STRING,  2, "" },

	{ "ftp_check_host",            TYPE_BOOLEAN, 2, "yes" },
	{ "ftp_cipher_suite",          TYPE_STRING,  1, "compat" },
	{ "ftp_host",                  TYPE_STRING,  2, "" },
	{ "ftp_port",                  TYPE_INTEGER, 2, "21" },
	{ "ftp_user",                  TYPE_STRING,  2, "anonymous" },
	{ "ftp_pass",                  TYPE_STRING,  2, "anonymous" },
	{ "ftp_secure",                TYPE_BOOLEAN, 2, "no" },
	{ "ftp_self_signed_certs",     TYPE_BOOLEAN, 1, "no" },
	{ "ftp_ssl_reuse",             TYPE_BOOLEAN, 2, "yes" },
	{ "ftp_upload_dir",            TYPE_STRING,  2, "" },

	{ "identd",                    TYPE_BOOLEAN, 3, "no" },
	{ "identd_fakenames",          TYPE_BOOLEAN, 1, "no" },
	{ "identd_port",               TYPE_INTEGER, 2, "113" },

	{ "sasl",                      TYPE_BOOLEAN, 2, "no" },
	{ "sasl_mechanism",            TYPE_STRING,  1, "PLAIN" },
	{ "sasl_username",             TYPE_STRING,  1, "" },
	{ "sasl_password",             TYPE_STRING,  1, "" },
	{ "sasl_x509",                 TYPE_STRING,  1, "client.pem" },

	{ "socks",                     TYPE_BOOLEAN, 2, "no" },
	{ "socks_atyp",                TYPE_INTEGER, 1, "0" },
	{ "socks_host",                TYPE_STRING,  1, "localhost" },
	{ "socks_port",                TYPE_STRING,  1, "9050" },

	{ "spell",                     TYPE_BOOLEAN, 2, "yes" },
	{ "spell_lang",                TYPE_STRING,  1, "en_US" },
	{ "spell_syswide",             TYPE_BOOLEAN, 1, "yes" },

	{ "chanserv_host",             TYPE_STRING,  1, "services." },
	{ "nickserv_host",             TYPE_STRING,  1, "services." },
	{ "qbot_host",                 TYPE_STRING,  1, "CServe.quakenet.org" },

	/* IRCv3 */
	{ "account_notify",            TYPE_BOOLEAN, 2, "yes" },
	{ "account_tag",               TYPE_BOOLEAN, 2, "yes" },
	{ "away_notify",               TYPE_BOOLEAN, 2, "no" },
	{ "batch",                     TYPE_BOOLEAN, 3, "yes" },
	{ "chghost",                   TYPE_BOOLEAN, 3, "yes" },
	{ "extended_join",             TYPE_BOOLEAN, 2, "yes" },
	{ "invite_notify",             TYPE_BOOLEAN, 2, "no" },
	{ "multi_prefix",              TYPE_BOOLEAN, 2, "yes" },
	{ "server_time",               TYPE_BOOLEAN, 2, "yes" },

	{ "part_message",              TYPE_STRING,  1, "" },
	{ "quit_message",              TYPE_STRING,  1, "Swirc IRC client" },

	{ "reconnect_backoff_delay",   TYPE_INTEGER, 1, STRINGIFY(RECONNECT_BACKOFF_DELAY_DEFAULT) },
	{ "reconnect_delay",           TYPE_INTEGER, 2, STRINGIFY(RECONNECT_DELAY_DEFAULT) },
	{ "reconnect_delay_max",       TYPE_INTEGER, 1, STRINGIFY(RECONNECT_DELAY_MAX_DEFAULT) },
	{ "reconnect_retries",         TYPE_INTEGER, 1, STRINGIFY(RECONNECT_RETRIES_DEFAULT) },

	{ "auto_op_yourself",          TYPE_BOOLEAN, 2, "yes" },
	{ "awaymsgs_in_privconv",      TYPE_BOOLEAN, 2, "yes" },
	{ "beeps",                     TYPE_BOOLEAN, 4, "yes" },
	{ "chg_guest_nick",            TYPE_BOOLEAN, 3, "yes" },
	{ "cipher_suite",              TYPE_STRING,  3, "compat" },
	{ "cmd_hist_size",             TYPE_INTEGER, 3, "50" },
	{ "cmd_type_prot",             TYPE_BOOLEAN, 3, "yes" },
	{ "connection_timeout",        TYPE_INTEGER, 2, "45" },
	{ "hostname_checking",         TYPE_BOOLEAN, 2, "yes" },
	{ "iconv_conversion",          TYPE_BOOLEAN, 2, "yes" },
	{ "joins_parts_quits",         TYPE_BOOLEAN, 2, "no" },
	{ "kick_close_window",         TYPE_BOOLEAN, 2, "yes" },
	{ "max_chat_windows",          TYPE_INTEGER, 2, "140" },
	{ "mouse",                     TYPE_BOOLEAN, 4, "no" },
	{ "mouse_events",              TYPE_STRING,  3, "wheel" },
	{ "notifications",             TYPE_BOOLEAN, 3, "yes" },
	{ "save_backlogs_to_disk",     TYPE_STRING,  2, "both" },
	{ "show_ping_pong",            TYPE_BOOLEAN, 3, "no" },
	{ "skip_motd",                 TYPE_BOOLEAN, 3, "no" },
	{ "ssl_verify_peer",           TYPE_BOOLEAN, 3, "yes" },
	{ "startup_greeting",          TYPE_BOOLEAN, 2, "yes" },
	{ "textbuffer_size_absolute",  TYPE_INTEGER, 1, "1500" },
	{ "theme",                     TYPE_STRING,  4, "default" },
};

/* -------------------------------------------------- */

/*lint -sem(get_hash_table_entry, r_null) */
static PCONF_HTBL_ENTRY
get_hash_table_entry(const char *name)
{
	PCONF_HTBL_ENTRY entry;

	if (name == nullptr)
		return nullptr;

	for (entry = hash_table[hash(name)];
	    entry != nullptr;
	    entry = entry->next) {
		if (strings_match(name, entry->name))
			return entry;
	}

	return nullptr;
}

static const char *
get_setting_type(const struct tagConfDefValues *cdv)
{
	if (cdv->type == TYPE_BOOLEAN)
		return "bool";
	else if (cdv->type == TYPE_INTEGER)
		return "int";
	else if (cdv->type == TYPE_STRING)
		return "string";
	return "unknown";
}

static std::string
get_string(const char *name, const char *type)
{
#define B1 Theme("notice_inner_b1")
#define B2 Theme("notice_inner_b2")
	std::string str(name);

	(void) str.append(B1).append(type).append(B2);
	(void) str.append(" ").append(Theme("notice_sep")).append(" ");

	if (!strings_match(name, "ftp_pass") &&
	    !strings_match(name, "sasl_password"))
		str.append(Config(name));
	else
		str.append(xstrnlen(Config(name), 80), '*');

	return str;
}

static void
hInstall(const char *name, const char *value)
{
	PCONF_HTBL_ENTRY	item;
	const bool		has_no_value = (value == nullptr ||
						*value == '\0');
	unsigned int		hashval;

	item        = static_cast<PCONF_HTBL_ENTRY>(xcalloc(sizeof *item, 1));
	item->name  = sw_strdup(name);
	item->value = sw_strdup(has_no_value ? "" : value);

	hashval             = hash(name);
	item->next          = hash_table[hashval];
	hash_table[hashval] = item;
}

static void hUndef(PCONF_HTBL_ENTRY) NONNULL;

static void
hUndef(PCONF_HTBL_ENTRY entry)
{
	PCONF_HTBL_ENTRY *indirect;

	indirect = addrof(hash_table[hash(entry->name)]);

	while (*indirect != entry)
		indirect = addrof((*indirect)->next);

	*indirect = entry->next;

	free(entry->name);
	free(entry->value);
	free(entry);
}

static void
init_missing_to_defs(void)
{
	FOREACH_CDV() {
		if (get_hash_table_entry(cdv_p->setting_name) == nullptr)
			hInstall(cdv_p->setting_name, cdv_p->value);
	}
}

static bool
is_recognized_setting(const char *setting_name)
{
	if (setting_name == nullptr || strings_match(setting_name, ""))
		return false;

	FOREACH_CDV() {
		if (strings_match(setting_name, cdv_p->setting_name))
			return true;
	}

	return false;
}

static void
output_value_for_specific_setting(const char *setting)
{
	PRINTTEXT_CONTEXT	ctx;

	printtext_context_init(&ctx, g_active_window, TYPE_SPEC3, true);

	FOREACH_CDV() {
		if (strings_match(setting, cdv_p->setting_name)) {
			printtext(&ctx, "%s", get_string(cdv_p->setting_name,
			    get_setting_type(cdv_p)).c_str());
			return;
		}
	}

	print_and_free("/set: no such setting", nullptr);
}

void
output_values_for_all_settings(void)
{
	PRINTTEXT_CONTEXT	ctx;

	printtext_context_init(&ctx, g_active_window, TYPE_SPEC3, true);

	FOREACH_CDV() {
		printtext(&ctx, "%s", get_string(cdv_p->setting_name,
		    get_setting_type(cdv_p)).c_str());
	}
}

void
output_values_for_all_settings_v2(void)
{
	char		*cp[2];
	char		 fmt[2][100];
	const int	 i = static_cast<int>(longest_set_count);
	int		 ret[2];

	cp[0] = &fmt[0][0];
	cp[1] = &fmt[1][0];

	ret[0] = snprintf(cp[0], sizeof(fmt[0]), "%%%ds %%7s %%s", i);
	ret[1] = snprintf(cp[1], sizeof(fmt[1]), "%%%ds %%7s %%s", i);

	if (ret[0] < 0 || static_cast<size_t>(ret[0]) >= sizeof(fmt[0]) ||
	    ret[1] < 0 || static_cast<size_t>(ret[1]) >= sizeof(fmt[1])) {
		printtext_print("err", "snprintf() error");
		return;
	}

	printtext_print("none", cp[0], "Name", "Type", "Value");
	printtext_print("none", cp[0], "----", "----", "-----");

	FOREACH_CDV() {
		const char	*name = cdv_p->setting_name;
		const char	*type = get_setting_type(cdv_p);
		std::string	 value("");

		if (!strings_match(name, "ftp_pass") &&
		    !strings_match(name, "sasl_password"))
			value.assign(Config(name));
		else
			value.assign(xstrnlen(Config(name), 20), '*');

		printtext_print("none", cp[1], name, type, value.c_str());
	}
}

static void
set_value_for_setting_ok_hook(const char *setting, const char *value)
{
	if (strings_match(setting, "dcc_upload_dir") ||
	    strings_match(setting, "ftp_upload_dir")) {
#if defined(OpenBSD) && OpenBSD >= 201811
		printtext_print("warn", "OpenBSD uses unveil()  --  "
		    "restart needed");
#else
		/* null */;
#endif
	} else if (strings_match(setting, "mouse") ||
		   strings_match(setting, "mouse_events")) {
		readline_mouse_init();
	} else if (strings_match(setting, "spell_lang") ||
		   strings_match(setting, "spell_syswide")) {
#ifdef HAVE_HUNSPELL
		spell_deinit();
		spell_init(true);
#else
		/* null */;
#endif
	}
	UNUSED_PARAM(value);
}

static bool
set_value_for_setting(const char *setting, const char *value,
    const char **err_reason)
{
	FOREACH_CDV() {
		if (strings_match(setting, cdv_p->setting_name)) {
			if (cdv_p->type == TYPE_BOOLEAN &&
			    !strings_match_ignore_case(value, "on") &&
			    !strings_match_ignore_case(value, "true") &&
			    !strings_match_ignore_case(value, "yes") &&
			    !strings_match_ignore_case(value, "off") &&
			    !strings_match_ignore_case(value, "false") &&
			    !strings_match_ignore_case(value, "no")) {
				*err_reason = "booleans must be on, true, yes, "
				    "off, false or no";
				return false;
			} else if (cdv_p->type == TYPE_INTEGER &&
			    !is_numeric(value)) {
				*err_reason = "integer not all numeric";
				return false;
			} else if (config_item_undef(setting) != 0) {
				*err_reason = "config_item_undef";
				return false;
			} else if (config_item_install(setting, value) != 0) {
				*err_reason = "config_item_install";
				return false;
			}

			config_do_save(g_config_file, "w");
			set_value_for_setting_ok_hook(setting, value);
			return true;
		}
	}

	*err_reason = "no such setting";
	return false;
}

static void
try_to_set_value_for_setting(const char *setting, const char *value)
{
	PRINTTEXT_CONTEXT	 ctx;
	const char		*err_reason = "no error";

	printtext_context_init(&ctx, g_active_window, TYPE_SPEC1_SUCCESS, true);

	FOREACH_CDV() {
		if (strings_match(setting, cdv_p->setting_name)) {
			if (!set_value_for_setting(setting, value, &err_reason))
				print_and_free(err_reason, nullptr);
			else
				printtext(&ctx, "ok");
			return;
		}
	}

	print_and_free("/set: no such setting", nullptr);
}

static void
write_config_header(FILE *fp)
{
	write_to_stream(fp, "# -*- mode: conf; -*-\n#\n# Swirc %s  --  "
	    "default config\n", g_swircVersion);
	write_to_stream(fp, "# Automatically generated at %s\n\n",
	    current_time("%c"));
}

/* -------------------------------------------------- */

PTEXTBUF
get_list_of_matching_settings(const char *search_var)
{
	PTEXTBUF	matches = textbuf_new();
	const size_t	varlen = strlen(search_var);

	FOREACH_CDV() {
		if (!strncmp(search_var, cdv_p->setting_name, varlen)) {
			textbuf_emplace_back(__func__, matches,
			    cdv_p->setting_name, 0);
		}
	}

	if (textbuf_size(matches) == 0) {
		textbuf_destroy(matches);
		return nullptr;
	}

	return matches;
}

void
config_init(void)
{
	size_t len = 0;

	ENTRY_FOREACH() {
		*entry_p = nullptr;
	}
	FOREACH_CDV() {
		if ((len = strlen(cdv_p->setting_name)) > longest_set_count)
			longest_set_count = len;
	}
}

void
config_deinit(void)
{
	PCONF_HTBL_ENTRY p, tmp;

	ENTRY_FOREACH() {
		for (p = *entry_p; p != nullptr; p = tmp) {
			tmp = p->next;
			hUndef(p);
		}
	}
}

void
config_lock_hash_table(void)
{
#if defined(UNIX)
	if (mlock(addrof(hash_table[0]), sizeof hash_table) == -1)
		err_log(errno, "%s: mlock", __func__);
#elif defined(WIN32)
	if (!VirtualLock(addrof(hash_table[0]), sizeof hash_table)) {
		err_log(0, "%s: VirtualLock: %s", __func__,
		    errdesc_by_last_err());
	}
#endif
}

void
config_unlock_hash_table(void)
{
#if defined(UNIX)
	if (munlock(addrof(hash_table[0]), sizeof hash_table) == -1)
		err_log(errno, "%s: munlock", __func__);
#elif defined(WIN32)
	if (!VirtualUnlock(addrof(hash_table[0]), sizeof hash_table)) {
		err_log(0, "%s: VirtualUnlock: %s", __func__,
		    errdesc_by_last_err());
	}
#endif
}

bool
config_bool(const char *setting_name, bool fallback_default)
{
	PCONF_HTBL_ENTRY item;

	if (setting_name == nullptr)
		err_exit(EINVAL, "%s", __func__);

	for (item = hash_table[hash(setting_name)];
	    item != nullptr;
	    item = item->next) {
		if (strings_match(setting_name, item->name)) {
			if (bool_true(item->value))
				return true;
			else if (bool_false(item->value))
				return false;
			else
				break;
		}
	}

	err_log(EINVAL, "warning: setting %s (bool): falling back to the "
	    "default", setting_name);
	return fallback_default;
}

char *
Config_mod(const char *setting_name)
{
	PCONF_HTBL_ENTRY item;

	if (setting_name == nullptr)
		return nullptr;

	for (item = hash_table[hash(setting_name)];
	    item != nullptr;
	    item = item->next) {
		if (strings_match(setting_name, item->name))
			return item->value;
	}

	return nullptr;
}

const char *
Config(const char *setting_name)
{
	PCONF_HTBL_ENTRY item;

	if (setting_name == nullptr)
		return "";

	for (item = hash_table[hash(setting_name)];
	    item != nullptr;
	    item = item->next) {
		if (strings_match(setting_name, item->name)) {
			if (!strings_match(setting_name, "sasl_password"))
				return item->value;
			else if (*(item->value) == g_decrypted_pass_sym ||
			    *(item->value) == g_encrypted_pass_sym ||
			    *(item->value) == g_unencrypted_pass_sym)
				return addrof(item->value[1]);
			else
				return "";
		}
	}

	return "";
}

errno_t
config_item_install(const char *name, const char *value)
{
	if (name == nullptr || value == nullptr)
		return EINVAL;
	else if (get_hash_table_entry(name))
		return EBUSY;
	else
		hInstall(name, value);
	return 0;
}

errno_t
config_item_undef(const char *name)
{
	PCONF_HTBL_ENTRY entry;

	if ((entry = get_hash_table_entry(name)) == nullptr)
		return ENOENT;

	hUndef(entry);
	return 0;
}

long int
config_integer(const struct integer_context *ctx)
{
	PCONF_HTBL_ENTRY item;
	long int val;

	if (ctx == nullptr)
		err_exit(EINVAL, "%s", __func__);

	for (item = hash_table[hash(ctx->setting_name)];
	    item != nullptr;
	    item = item->next) {
		if (strings_match(ctx->setting_name, item->name)) {
			if (getval_strtol(item->value,
			    ctx->lo_limit, ctx->hi_limit, &val))
				return val;
			else
				break;
		}
	}

	err_log(ERANGE, "warning: setting %s (%ld-%ld): fallback value is %ld",
	    ctx->setting_name, ctx->lo_limit, ctx->hi_limit,
	    ctx->fallback_default);
	return ctx->fallback_default;
}

static int
get_flags(const char *mode)
{
	int flags = 0;

	if (mode == nullptr)
		err_exit(EINVAL, "%s: null mode", __func__);
	else if (strings_match(mode, "a"))
		flags = g_open_flags[OPFL_APPEND];
	else if (strings_match(mode, "w"))
		flags = g_open_flags[OPFL_WRITE];
	else if (strings_match(mode, "a+"))
		flags = g_open_flags[OPFL_APLUS];
	else if (strings_match(mode, "w+"))
		flags = g_open_flags[OPFL_WPLUS];
	else
		err_exit(EINVAL, "%s: unsupported mode", __func__);
	return (flags);
}

void
config_create(const char *path, const char *mode)
{
	FILE	*fp;
	int	 fd;

#if defined(UNIX)
	if ((fd = open(path, get_flags(mode), g_open_modes)) < 0)
		err_sys("%s: open", __func__);
#elif defined(WIN32)
	if ((errno = _sopen_s(&fd, path, get_flags(mode), _SH_DENYWR,
	    g_open_modes)) != 0)
		err_sys("%s: _sopen_s", __func__);
#endif
	else if ((fp = fdopen(fd, mode)) == nullptr)
		err_sys("%s: fdopen", __func__);

	write_config_header(fp);

	FOREACH_CDV() {
		write_setting(fp, cdv_p->setting_name, cdv_p->value, true,
		    cdv_p->padding);
	}

	fclose_ensure_success(fp);
}

void
config_do_save(const char *path, const char *mode)
{
	FILE	*fp;
	int	 fd;

#if defined(UNIX)
	if ((fd = open(path, get_flags(mode), g_open_modes)) < 0)
		err_sys("%s: open", __func__);
#elif defined(WIN32)
	if ((errno = _sopen_s(&fd, path, get_flags(mode), _SH_DENYWR,
	    g_open_modes)) != 0)
		err_sys("%s: _sopen_s", __func__);
#endif
	else if ((fp = fdopen(fd, mode)) == nullptr)
		err_sys("%s: fdopen", __func__);

	write_config_header(fp);

	FOREACH_CDV() {
		if (!strings_match(cdv_p->setting_name, "sasl_password")) {
			write_setting(fp, cdv_p->setting_name, Config
			    (cdv_p->setting_name), true, cdv_p->padding);
		} else {
			char		c;
			std::string	str("");

			if ((c = get_sasl_passwd_type()) ==
			    g_decrypted_pass_sym) {
				/*
				 * Don't save the decrypted SASL pass
				 */

				str.push_back(g_encrypted_pass_sym);
				str.append(g_encrypted_sasl_pass ?
				    g_encrypted_sasl_pass : "");
			} else {
				str.push_back(c);
				str.append(Config(cdv_p->setting_name));
			}

			write_setting(fp, cdv_p->setting_name, str.c_str(),
			    true, cdv_p->padding);
		}
	}

	fclose_ensure_success(fp);
}

void
config_readit(const char *path, const char *mode)
{
	FILE *fp;

	fp = fopen_exit_on_error(path, mode);

	Interpreter_processAllLines(fp, path, is_recognized_setting,
	    config_item_install);

	if (feof(fp)) {
		fclose_ensure_success(fp);
		init_missing_to_defs();
	} else if (ferror(fp)) {
		err_quit("%s: %s", __func__, g_fgets_nullret_err1);
	} else {
		err_msg("%s: %s", __func__, g_fgets_nullret_err2);
		abort();
	}
}

char
get_sasl_passwd_type(void)
{
	PCONF_HTBL_ENTRY	item;
	static const char	setting_name[] = "sasl_password";

	for (item = hash_table[hash(setting_name)];
	    item != nullptr;
	    item = item->next) {
		if (strings_match(setting_name, item->name)) {
			if (*(item->value) == g_decrypted_pass_sym ||
			    *(item->value) == g_encrypted_pass_sym ||
			    *(item->value) == g_unencrypted_pass_sym)
				return *(item->value);
			else
				break;
		}
	}

	// XXX: may want to return something else
	return g_unencrypted_pass_sym;
}

#ifdef HAVE_LIBIDN
static const char *
get_sasl(const char *what, char *buf, size_t bufsize)
{
	Stringprep_profile_flags	 flags;
	char				*sp_out = nullptr;
	char				*str = nullptr;
	int				 ret;

	if (strings_match(Config(what), "")) {
		return nullptr;
	} else if ((str = stringprep_locale_to_utf8(Config(what))) == nullptr ||
		    sw_strcpy(buf, str, bufsize) != 0) {
		idn_free(str);
		return nullptr;
	}

	flags = static_cast<Stringprep_profile_flags>(0); // NOLINT

	if ((ret = stringprep_profile(str, &sp_out, "SASLprep", flags)) ==
	    STRINGPREP_OK && sw_strcpy(buf, sp_out, bufsize) == 0) {
		idn_free(sp_out);
		idn_free(str);
		return buf;
	}
	if (ret != STRINGPREP_OK) {
		err_log(0, "get_sasl: stringprep_profile: %s "
		    "(using fallback solution...)", stringprep_strerror
		    (static_cast<Stringprep_rc>(ret)));
	}
	idn_free(sp_out);
	idn_free(str);
	return buf;
}
#endif

const char *
config_get_normalized_sasl_username(void)
{
#ifdef HAVE_LIBIDN
	static char buf[SASL_USERNAME_MAXLEN] = { '\0' };
	return get_sasl("sasl_username", &buf[0], ARRAY_SIZE(buf));
#else
	/*
	 * !HAVE_LIBIDN
	 */

	if (strings_match(Config("sasl_username"), ""))
		return nullptr;
	return Config("sasl_username");
#endif
}

const char *
config_get_normalized_sasl_password(void)
{
#ifdef HAVE_LIBIDN
	static char buf[SASL_PASSWORD_MAXLEN] = { '\0' };
	return get_sasl("sasl_password", &buf[0], ARRAY_SIZE(buf));
#else
	/*
	 * !HAVE_LIBIDN
	 */

	if (strings_match(Config("sasl_password"), ""))
		return nullptr;
	return Config("sasl_password");
#endif
}

/* -------------------------------------------------- */

/*
 * usage: /set [[setting] [value]]
 */
void
cmd_set(const char *data)
{
	char		*dcopy;
	char		*state = const_cast<char *>("");
	const char	*setting, *value;

	if (strings_match(data, "")) {
		output_values_for_all_settings_v2();
		return;
	}

	dcopy = sw_strdup(data);
	(void) strFeed(dcopy, 1);

	if ((setting = strtok_r(dcopy, "\n", &state)) == nullptr)
		printtext_print("err", "fatal error (shouldn't happen)");
	else if ((value = strtok_r(nullptr, "\n", &state)) == nullptr)
		output_value_for_specific_setting(setting);
	else if ((strings_match(setting, "ftp_secure") ||
	    strings_match(setting, "ftp_ssl_reuse")) &&
	    !ftp::can_change_opts())
		printtext_print("err", "not possible (connection active)");
	else if (strings_match(setting, "sasl_password"))
		printtext_print("err", "please use /sasl");
	else
		try_to_set_value_for_setting(setting, value);

	free(dcopy);
}

/* -------------------------------------------------- */

long int
get_reconnect_backoff_delay(void)
{
	struct integer_context ctx("reconnect_backoff_delay", 0, 99,
	    RECONNECT_BACKOFF_DELAY_DEFAULT);

	return config_integer(&ctx);
}

long int
get_reconnect_delay(void)
{
	struct integer_context ctx("reconnect_delay", 0, 999,
	    RECONNECT_DELAY_DEFAULT);

	return config_integer(&ctx);
}

long int
get_reconnect_delay_max(void)
{
	struct integer_context ctx("reconnect_delay_max", 0, 999,
	    RECONNECT_DELAY_MAX_DEFAULT);

	return config_integer(&ctx);
}

long int
get_reconnect_retries(void)
{
	struct integer_context ctx("reconnect_retries", 0, 999,
	    RECONNECT_RETRIES_DEFAULT);

	return config_integer(&ctx);
}
