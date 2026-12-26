# one_owner.awk — each message of a language keeps ONE translation (luci-i18n-peterpon).
#
#   awk -v out=DIR -f one_owner.awk FIRST.po SECOND.po …      (one language's catalogues, the owner of a shared message first)
#
# LuCI looks a text up in every catalogue it finds, in the order the directory gives them: where two catalogues translate the same
# message differently, chance decides which one a page shows. This writes each catalogue to DIR under its own file name without the
# messages an earlier one has translated. A catalogue that loses none is written as it was, so its .lmo stays the stock package's.
# An empty translation, or one equal to the English text (po2lmo keeps neither), owns nothing.
#
# A .po file's entries are paragraphs (RS = ""): comments, msgctxt, msgid, msgid_plural, msgstr or msgstr[N], each maybe continued on
# quoted lines.
function body(l) { sub(/^[^"]*"/, "", l); sub(/"[^"]*$/, "", l); return l }
BEGIN { RS = ""; FS = "\n"; SEP = sprintf("%c", 1) }
FNR == 1 {
	if (to) close(to)
	n = split(FILENAME, p, "/"); to = out "/" p[n]; first = 1
}
{
	ctx = id = plural = str = where = ""
	for (i = 1; i <= NF; i++) {
		if ($i ~ /^msgctxt "/) where = "c"
		else if ($i ~ /^msgid "/) where = "i"
		else if ($i ~ /^msgid_plural "/) { where = "p"; plural = 1 }
		else if ($i ~ /^msgstr[ \[]/) where = "s"
		else if ($i !~ /^"/) continue
		if (where == "c") ctx = ctx body($i)
		else if (where == "i") id = id body($i)
		else if (where == "s") str = str body($i)
	}
	key = ctx SEP id SEP plural
	if (id != "" && (key in owner) && owner[key] != FILENAME) next
	if (id != "" && str != "" && (str != id || ctx != "" || plural)) owner[key] = FILENAME
	printf "%s%s\n", first ? "" : "\n", $0 > to
	first = 0
}
