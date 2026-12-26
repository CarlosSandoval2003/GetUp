// Sentinel-secret test: none of these values may survive redaction.
#include "Redact.h"

#include <cstdio>
#include <string>

static int failures = 0;

static void expectGone(const char *input, const char *secret)
{
	const std::string out = getup::redactSecrets(input);
	if (out.find(secret) != std::string::npos) {
		std::fprintf(stderr, "LEAK: '%s' survived in '%s'\n", secret, out.c_str());
		++failures;
	}
}

static void expectEq(const char *input, const char *expected)
{
	const std::string out = getup::redactSecrets(input);
	if (out != expected) {
		std::fprintf(stderr, "MISMATCH: got '%s' expected '%s'\n", out.c_str(), expected);
		++failures;
	}
}

int main()
{
	expectGone("connect rtmps://live.example.com:443/app/SENTINEL_KEY_1 failed", "SENTINEL_KEY_1");
	expectGone("rtmp://user:SENTINEL_PW_2@127.0.0.1:1935/live/a?token=SENTINEL_TOK_3", "SENTINEL_PW_2");
	expectGone("rtmp://127.0.0.1/live/a?token=SENTINEL_TOK_3", "SENTINEL_TOK_3");
	expectGone("stream_key=SENTINEL_KEY_4 ok", "SENTINEL_KEY_4");
	expectGone("Authorization: SENTINEL_AUTH_5", "SENTINEL_AUTH_5");
	expectGone("password: SENTINEL_PW_6", "SENTINEL_PW_6");
	getup::addKnownSecret("live_SENTINEL7");
	getup::addKnownSecret("live_SENTINEL7_long");
	getup::addKnownSecret("kbps"); // too short to be a key
	getup::addKnownSecret("live%2BSENTINEL8%2f%zz%4");
	expectEq("refused live%2BSENTINEL8%2f%zz%4 and live+SENTINEL8/%zz%4.", "refused <redacted> and <redacted>.");
	expectEq("play live_SENTINEL7_long, live_SENTINEL7.", "play <redacted>, <redacted>.");
	expectEq("rtmps://live.example.com:443/app/k", "rtmps://live.example.com:443/<redacted>");
	expectEq("no secrets here, 6000 kbps", "no secrets here, 6000 kbps");
	expectEq("rtmp://me:p@ss@host:1935/live and rtmp://me:pass@", "rtmp://host:1935/<redacted> and rtmp:///<redacted>");
	expectEq("open file:///C:/a.png, key : one two", "open file:///C:/a.png, key : <redacted> two");
	expectEq("Authorization: Bearer abc.def next", "Authorization: <redacted> next");
	expectEq("Authorization: Bearer", "Authorization: <redacted>");
	expectEq("key=", "key=");
	expectEq("://", "://");
	expectEq("", "");
	const std::string word(300000, 'a'); // as long as a line can be in the report; std::regex threw with 4000
	expectEq(word.c_str(), word.c_str());
	expectEq(("key=" + word).c_str(), "key=<redacted>");
	expectEq(("rtmp://h/" + word).c_str(), "rtmp://h/<redacted>");
	std::string slashes, equals;
	while (slashes.size() < word.size())
		slashes += "a:///", equals += "key= ";
	expectEq(slashes.c_str(), slashes.c_str());
	expectGone(equals.c_str(), "key= key= ");
	if (failures) {
		std::fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	std::puts("redact_test: all passed");
	return 0;
}
