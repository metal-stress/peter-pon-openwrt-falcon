// SPDX-License-Identifier: GPL-2.0-only
// ponfigurator: the page's script — no framework, no outside resource.
//
// TWO HALVES. The RENDERERS (R below) are pure: a document of the program's API in, a "view" out — an object whose keys name
// the page's hooks and whose values are what goes there (text, nodes made through the one element helper h, or null: the hook
// is hidden). They read nothing else and touch no page, so tests run them under node with a stand-in document. The WIRING
// (the bottom half, browser only) calls the API, keeps the state, puts each view into the page and moves between the panels.
// LANGUAGE. The English text is the key. _("…", values) is a text of the pages; T(text) one the program or an installer made: it is
// recognised by the same keys (the program's own message formats), sentence by sentence. A text without a translation stays
// English and is marked so. A renderer's texts carry marks, which become elements where they are put into the page: EN … END the
// English (<span lang="en" dir="ltr">), RUN … END a command (<code dir="ltr">: one click selects it and nothing beside it), VAL … END a
// value in a right-to-left text (<bdi dir="ltr">). tools/i18n.py collects the texts; "// where:" lines tell the translators where the next ones are shown.
// PRIVATE VALUES (passwords, serial, PLOAM password, LOID and its password, MAC) live only in password inputs: a renderer never
// reads one (a module's state gives "set" / "not set"), nothing is logged, nothing goes into a URL.
"use strict";

// ---------------------------------------------------------------------------------------------------- the element helper
// makeH(doc) -> h(tag, attrs, ...children): attrs "class" is the class name, every other one an attribute (true: present,
// false / null: absent); a child is a node or a text (null and false are left out; arrays are flattened)
function makeH(doc) {
	return function h(tag, attrs, ...kids) {
		const e = doc.createElement(tag);
		for (const k of Object.keys(attrs || {})) {
			const v = attrs[k];
			if (v === false || v === null || v === undefined)
				continue;
			if (k === "class")
				e.className = v;
			else
				e.setAttribute(k, v === true ? "" : String(v));
		}
		for (const c of kids.flat(Infinity)) {
			if (c === null || c === false || c === undefined)
				continue;
			for (const n of typeof c === "string" ? textNodes(doc, c) : [c])
				e.append(n);
		}
		return e;
	};
}

// ---------------------------------------------------------------------------------------------------- the language
const N_ = (s) => s;
const EN = "\ue000", END = "\ue001", RUN = "\ue002", VAL = "\ue003";
const L = { code: "en", rtl: false, map: new Map(), keys: new Map(), pats: [], seen: new Map() };

// two texts that differ only in the first letter's case or the final full stop are one key
const norm = (s) => { s = s.replace(/([^.])\.$/, "$1"); return s.slice(0, 1).toLowerCase() + s.slice(1); };
const plain = (s) => String(s).replace(/[\ue000-\ue003]/g, "");
const inEnglish = (s) => EN + plain(s) + END;
const isEnglish = (s) => s[0] === EN && s.indexOf(END) === s.length - 1;

// a text with its marks -> the nodes it is in the page
function textNodes(doc, s) {
	const out = [], open = [];
	if (L.code === "zh-cn")                             // (its full stop and its colon bring their own space)
		s = s.replace(/([\u3002\uff01\uff1f\uff1a])(\ue001*) /g, "$1$2");
	for (const p of s.split(/([\ue000-\ue003])/).filter(Boolean)) {
		if (p === END) {
			open.pop();
			continue;
		}
		const mark = p === EN ? ["span", { lang: "en", dir: "ltr" }] : p === RUN ? ["code", { class: "run", dir: "ltr" }]
			: p === VAL ? ["bdi", { dir: "ltr" }] : null;
		const n = mark ? doc.createElement(mark[0]) : doc.createTextNode(p);
		for (const k of Object.keys(mark ? mark[1] : {}))
			n.setAttribute(k, mark[1][k]);
		if (open.length)
			open[open.length - 1].append(n);
		else
			out.push(n);
		if (mark)
			open.push(n);
	}
	return out;
}

// setLanguage(code, keys, texts): the texts in the keys' order ("" none yet); "en": the texts as they are written here
function setLanguage(code, keys, texts) {
	L.code = code;
	L.rtl = code === "ar";
	L.map = new Map();
	L.keys = new Map();
	L.pats = [];
	L.seen = new Map();
	if (code === "en")
		return;
	keys.forEach((k, i) => {
		const n = norm(k);
		L.map.set(n, texts[i] || "");
		L.keys.set(n, k);
		if (!/%[sd]/.test(n))
			return;
		const src = n.split(/(%[sd])/).map((p) => (p === "%s" ? "([\\s\\S]*?)" : p === "%d" ? "(\\d+)"
			: p.replace(/%%/g, "%").replace(/[.*+?^${}()|[\]\\]/g, "\\$&"))).join("");
		L.pats.push({ re: new RegExp("^" + src + "$"), n, len: n.replace(/%[sd]/g, "").length });
	});
	L.pats.sort((a, b) => b.len - a.len);
}

// the commands of a text: what stands after a colon or in brackets and starts as one (tools/i18n.py holds every translation to them)
const COMMAND = /(?<=: |.\()(?:(?:ponfigurator|fw_setenv|sh|cat|sysupgrade|scp) |--)[^(—]*?(?=\.?$| \(| —| …|\))/g;

// the values into a text's %s and %d (%2$s: the second), the commands of its key set apart; in a right-to-left text each value is, too, so
// that a path or an address reads from left to right and moves nothing around it — together with the name before it ("Peter-Pon" and its release)
// or the unit after it ("256 KB"). In Chinese a space stands between a character and a letter or a digit, and nowhere else
function fill(s, args, key) {
	let i = 0;
	const apart = (v) => (L.rtl && /[A-Za-z0-9]/.test(v) && !/[\u0590-\u08ff\ue000-\ue003]/.test(v) ? VAL + v + END : v);
	for (const c of (L.code !== "en" && key && key.match(COMMAND)) || []) {
		const at = new RegExp(c.split(/%s/).map((p) => p.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).join("%(?:\\d+\\$)?s")).exec(s);
		if (at)
			s = s.slice(0, at.index) + RUN + at[0] + END + s.slice(at.index + at[0].length);
	}
	if (L.rtl)                                          // (".7z" keeps its dot in front)
		s = s.replace(/(^|[\s(])(\.[a-z0-9]+)/g, "$1" + VAL + "$2" + END);
	const next = (n) => String(args[n ? n - 1 : i++]);
	const marked = (v) => /[\u0590-\u08ff\ue000-\ue003]/.test(v);
	return s.replace(/( )?(Peter-Pon )?%(?:%|(?:(\d+)\$)?[sd])( [KM]B\b)?/g, (m, gap, name, n, unit, at) => {
		if (/%%/.test(m))
			return m.replace("%%", "%");
		const v = next(n), all = (name || "") + v + (unit || "");
		const han = (c) => /[\u4e00-\u9fff]/.test(c || "");
		if (L.code === "zh-cn")
			return (gap && !(han(s[at - 1]) && han(all[0])) ? gap : "") + all + (/[A-Za-z0-9]$/.test(all) && han(s[at + m.length]) ? " " : "");
		return (gap || "") + (L.rtl && !marked(v) ? apart(all) : all);
	});
}

const upper = (s) => s.slice(0, 1).toLocaleUpperCase(L.code) + s.slice(1);
// a translation's first letter, where the English has another one here than in its key ("Image 1" of "image %d"); a value keeps its own
function cased(out, t, n, was) {
	const big = (s) => /^[A-Z]/.test(s), here = big(was), there = big(L.keys.get(n));
	return here === there || !/^[A-Za-z][a-z' ]/.test(was) || /^%/.test(t) ? out
		: here ? upper(out) : /^.[A-Z]/.test(out) ? out : out.slice(0, 1).toLocaleLowerCase(L.code) + out.slice(1);
}
const arrow = () => (L.rtl ? " ← " : " → ");

// a text of the pages, with its values
function _(key, ...args) {
	const t = L.code === "en" ? key : L.map.get(norm(key));
	return !t ? inEnglish(fill(key, args)) : L.code === "en" ? fill(t, args) : cased(fill(t, args, key), t, norm(key), key);
}

// the key a text was made from: {n, args}, null when it is none of ours. A value that would hold the end of a sentence is a key
// too short for this text, not its key
function keyOf(s) {
	const n = norm(s);
	if (L.map.has(n))
		return { n, args: [] };
	for (const p of L.pats) {
		const m = p.re.exec(n);
		if (m && !m.slice(1).some((v) => !v || /[.!?] [A-Z]/.test(v)))
			return { n: p.n, args: m.slice(1).map((v, i) => (!i && p.n[0] === "%" ? s[0] + v.slice(1) : v)) };      // ("ImageA": as it was)
	}
	return null;
}

// a value inside a text: a text of its own, a name or a path, or words that stay English
function value(v) {
	const k = keyOf(v);
	if (k)
		return said(k, v);
	return /[A-Za-z]{2,} [a-z]{2,}|(^| )[a-z]{2,} [A-Za-z]{2,}/.test(v) && !/[/\\]|\.\w{1,4}$|^sim:/.test(v) ? inEnglish(v) : v;
}

// a recognised text in the language: its first letter and its full stop as the English has them. With a value that stays English
// all of it does: no sentence is half in one language and half in another
function said(k, was) {
	const t = L.map.get(k.n), args = k.args.map(value);
	if (!t || args.some((v) => v.includes(EN)))
		return inEnglish(was);
	const first = /^%(?:(\d+)\$)?s/.exec(t);
	let out = cased(fill(t, args, k.n), t, k.n, was);
	if (first && /^[A-Z]/.test(was) && keyOf(k.args[(first[1] || 1) - 1]))         // (a text of ours in the first place: "Образ 1 …")
		out = upper(out);
	if (/[^.]\.$/.test(was) && !/[.!?:\u2026\u3002\uff01\uff1f\u061f]$/.test(out))
		out += L.code.startsWith("zh") ? "\u3002" : ".";
	else if (!/[.!?]$/.test(was))
		out = out.replace(/([^.])[.\u3002]$/, "$1");
	return out;
}

// one sentence, or a label or a sentence with what follows its colon: null when none of ours is in it
function oneOf(s) {
	const k = keyOf(s);
	if (k)
		return said(k, s);
	for (let i = s.indexOf(": "); i > 0; i = s.indexOf(": ", i + 2)) {
		const head = s.slice(0, i), rest = s.slice(i + 2);
		if (L.map.has(norm(head + ":")))
			return _(head + ":") + " " + T(rest);
		const c = keyOf(head);
		if (c)
			return said(c, head + ".") + " " + T(rest);
	}
	return null;
}

// a text the program or an installer made, in the page's language. T: as sentences · label: as it is
function T(text) {
	return sentence(text) && (L.code === "en" ? sentence(text) : translated(sentence(text)));
}
function label(text) {
	return !text || L.code === "en" ? text || "" : translated(text);
}
function translated(text) {
	if (L.seen.has(text))
		return L.seen.get(text);
	const out = text.split("\n").filter(Boolean).map((line) => {
		const p = line.split(/(?<=[.!?]) (?=[^a-z\s])/), done = [];
		for (let i = 0; i < p.length;) {
			let j = p.length, r = null;
			while (j > i && (r = oneOf(p.slice(i, j).join(" "))) === null)
				j--;
			if (r === null) {
				j = i + 1;
				const parts = p[i].split(/; (?=\S)/);
				r = parts.length > 1 && parts.some((x) => keyOf(x)) ? parts.map((x) => T(x)).join(" ") : inEnglish(p[i]);
			}
			const last = done.length - 1;
			if (last >= 0 && isEnglish(done[last]) && isEnglish(r))
				done[last] = inEnglish(done[last] + " " + r);
			else
				done.push(r);
			i = j;
		}
		return done.join(" ");
	}).join("\n");
	L.seen.set(text, out);
	return out;
}

// what an installer said, whole: in the language when all of it is, else its own English, in a block with a line of ours above it
const whole = (text) => { const t = T(text); return t.includes(EN) ? inEnglish(sentence(text)) : t; };
function installerSays(h, text) {
	const t = whole(text);
	return t.includes(EN) ? [h("span", { class: "says" }, _("The installer's own message, in English:")),
		h("span", { class: "own", lang: "en", dir: "ltr" }, plain(t))] : [t];
}

// ---------------------------------------------------------------------------------------------------- small words
function mb(bytes) {
	if (typeof bytes !== "number")
		return "";
	if (bytes >= 1048576)
		return _("%s MB", Math.round(bytes / 104857.6) / 10);
	return _("%s KB", Math.max(1, Math.round(bytes / 1024)));
}
function slotWords(name) {
	const m = /^image(\d)$/.exec(name);
	return m ? _("image %d", m[1]) : name;
}
function clock(s) {
	s = Math.max(0, Math.floor(s || 0));
	return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
}
function host(address) {
	// the host of an address as the program takes it (host, host:port, [v6]:port); "" for a simulated module
	if (!address || address.startsWith("sim:"))
		return "";
	const m = /^\[([^\]]+)\](?::\d+)?$/.exec(address);
	if (m)
		return m[1];
	const parts = address.split(":");
	return parts.length === 2 ? parts[0] : address;
}
function sentence(s) {
	// a message as a sentence: its first letter up (unless its first word is a name: a file, a path, an option), a full stop
	s = String(s || "").trim();
	if (!s)
		return "";
	if (!/[./\d_:]|^(mtd|omng|sysupgrade)$/.test(s.split(/\s/)[0].replace(/[.:]$/, "")))
		s = s[0].toUpperCase() + s.slice(1);
	return /[.!?:]$/.test(s) ? s : s + ".";
}
function nothingWritten(text) {
	return /nothing was written/i.test(text) ? "" : " " + _("Nothing was written.");
}
// commands a person runs by hand: always said where they run
function cmds(h, list) {
	const c = (list || []).filter((x) => typeof x === "string" && x).map((x) => h("code", { class: "cmd", dir: "ltr" }, x));
	return c.length ? [h("span", { class: "where-cmd" }, _("On the module, over SSH:"))].concat(c) : [];
}

// the page's set-up fields: its data-key -> the API's key, and the label the page shows (a refusal names the field so)
// where: Set up: a field's name
const SETUP_KEYS = {
	ipaddr: ["address", N_("Address")], netmask: ["netmask", N_("Netmask")], gateway: ["gateway", N_("Gateway")], dns: ["dns", N_("Name server")],
	password: ["root_password", N_("Module password")], persona: ["model", N_("ONT model")], nSerial: ["serial", N_("Serial number")],
	ploam_password: ["ploam_password", N_("PLOAM password")], omci_loid: ["loid", N_("LOID")], omci_lpwd: ["loid_password", N_("LOID password")],
	macaddr: ["mac", N_("MAC address")]
};
const API_LABEL = {};
for (const k of Object.keys(SETUP_KEYS))
	API_LABEL[SETUP_KEYS[k][0]] = SETUP_KEYS[k][1];
API_LABEL.ploam_password_format = "PLOAM password";
const named = (k) => (API_LABEL[k] ? _(API_LABEL[k]) : k);

// what each installation does, in plain words (the module panel's verdict; the key is the installation's script)
// where: The module: what the installation does
const SCRIPT_WORDS = {
	"install.sh": N_("Peter-Pon will be written into the image that is not running. The firmware running now stays in the other image as the way back."),
	"g010sa.sh": N_("The flash layout will be converted to two images and Peter-Pon written into it. The backup made first is the way back."),
	"pmg3000.sh": N_("Peter-Pon will replace both of the vendor's images. The backup made first is the way back.")
};

// ---------------------------------------------------------------------------------------------------- the renderers
const R = {};

// where: The module
// the detect document -> the module panel
R.module = function (d, h) {
	const v = {};
	const b = d.board || {}, fl = d.flash || {}, fw = d.firmware || {}, sl = d.slots || {}, id = d.identity || {}, c = d.connection || {};
	v["f:board"] = !b.name ? _("not a board this program knows") : b.verdict === "likely" ? _("%s (likely match)", b.name)
		: b.verdict === "conflicting" ? _("%s (conflicting signs)", b.name) : b.name + (b.verdict && b.verdict !== "certain" ? " (" + b.verdict + ")" : "");
	const part = fl.part ? (fl.maker ? fl.maker + " " : "") + fl.part.toUpperCase() : "";
	v["f:flash"] = [fl.size_bytes ? mb(fl.size_bytes) : "", part].filter(Boolean).join(" · ") || "—";
	v["f:firmware"] = fw.family === "peterpon" ? "Peter-Pon " + (fw.revision || "")
		: fw.family === "vendor_sdk" ? _("the vendor's firmware or a community build of it")
		: fw.family === "openwrt" ? _("a community OpenWrt build") : _("a firmware this program does not know");
	v.slots = R.slots(d, h);
	// the identity values grouped by their state (set · not set · not read), each name once
	const ids = [[_("serial"), id.serial], ["MAC", id.mac], [_("PLOAM password"), id.ploam_password], ["LOID", id.loid],
		[_("LOID password"), id.loid_password]];
	const grp = (test) => ids.filter((x) => test(x[1] || {})).map((x) => x[0]).join(", ");
	const on = grp((x) => x.present === true), off = grp((x) => x.present === false),
	      unread = grp((x) => x.present !== true && x.present !== false);
	v["f:identity"] = [on && _("Set: %s", on), off && _("Not set: %s", off), unread && _("Not read: %s", unread)].filter(Boolean).join(" · ");
	// the fingerprint as the transport gives it, its "SHA256:" included (as OpenSSH prints one)
	v["f:hostkey"] = c.host_key_sha256 ? (c.host_key_type ? c.host_key_type + " " : "") +
		(c.host_key_sha256.startsWith("SHA256:") ? "" : "SHA256:") + c.host_key_sha256 : "—";
	const vd = d.verdict || {};
	if (vd.verdict === "peterpon") {
		v.verdict = _("This module runs Peter-Pon.");
		const imgs = sl.images || [], other = imgs.find((x) => !x.runs);
		v["verdict-why"] = _("Release %s.", fw.revision || "?") + " " + (imgs.length === 2
			? _("Set it up, install a release, or switch the image that starts.") : _("Set it up, or install a release."));
		v.actions = ["to-setup", "to-upgrade"].concat(imgs.length === 2 && other && other.holds !== "none" && other.holds !== "unknown"
			&& !other.starts_next ? ["to-switch"] : []);
	} else if (vd.verdict === "supported") {
		v.verdict = _("Peter-Pon can be installed on this module.");
		v["verdict-why"] = SCRIPT_WORDS[vd.script] ? _(SCRIPT_WORDS[vd.script]) : T(vd.why);
		v.actions = ["to-install"];
	} else {
		v.verdict = _("This program cannot install Peter-Pon here.");
		const reasons = String(vd.why || "").split(/;\s+/).concat((d.errors || []).map(String)).map(T).filter(Boolean);
		v["verdict-why"] = reasons.join(" ") || _("The probe gave no reason.");
		v.actions = [];
	}
	return v;
};

// what an image holds, in words
function holdsWords(x) {
	return x.holds === "peterpon" ? "Peter-Pon " + (x.release || "") : x.holds === "other" ? _("Vendor or community firmware")
		: x.holds === "none" ? _("No firmware image") : _("Not read");
}

// the detect document's slots -> the module panel's table (Image · Holds · state words), its header row first
R.slots = function (d, h) {
	const imgs = ((d.slots || {}).images) || [];
	if (!imgs.length)
		return [h("tr", {}, h("td", {}, _("Images")), h("td", {}, _("the running image could not be determined")), h("td", {}))];
	return [h("tr", {}, h("th", {}, _("Image")), h("th", {}, _("Holds")), h("th", {}))].concat(imgs.map((x) => {
		const words = [x.runs ? _("runs now") : "", x.starts_next ? _("starts next") : ""].filter(Boolean).join(" · ");
		return h("tr", {}, h("td", {}, d.slots.single ? _("single image") : slotWords(x.name)),
			h("td", {}, holdsWords(x) + (x.bytes ? " · " + mb(x.bytes) : "")),
			h("td", { class: words ? "now" : null }, words));
	}));
};

// the image numbers of a two-slot module: {run: "image 0", other: "image 1"} ("" when unknown)
function slotPair(d) {
	const imgs = ((d.slots || {}).images) || [];
	const r = imgs.find((x) => x.runs), o = imgs.find((x) => !x.runs);
	return { run: r ? slotWords(r.name) : "", other: o ? slotWords(o.name) : "" };
}

// the install's choices on this module (the detect document's install_choices) -> the Where / Then start from radios and the
// carry box; nothing when the module offers no choice (one slot, a conversion: the script's only way)
// where: Install: the choices
R.choices = function (d, h) {
	const c = d.install_choices || {}, pp = (d.verdict || {}).verdict === "peterpon", n = slotPair(d);
	const W = {
		other: pp ? _("The other image (%s) — this one stays as it is", n.other)
			: _("The other image (%s) — the firmware that runs now stays in %s", n.other, n.run),
		inplace: _("This image, in place — settings kept"),
		both: pp ? _("Both images") : _("Both images — Peter-Pon replaces the firmware that runs now too")
	};
	const S = { new: _("The new image (%s)", n.other), keep: _("Keep starting %s", n.run) };
	const radios = (name, list, words) => list.map((x, i) => h("label", {}, h("input", { type: "radio", name, value: x,
		checked: i === 0 }), h("span", {}, words[x] || x)));
	return {
		where: (c.where || []).length ? radios("where", c.where, W) : null,
		start: (c.start || []).length ? radios("start", c.start, S) : null,
		carry: !!c.carry
	};
};

// whose a release is (its "signature"), in one sentence; doubtful: its signature does not prove it, so it is asked about
R.whose = (s) => (s === "signed" ? _("Signed by the Peter-Pon project.")
	: s === "changed" ? _("This release was changed or damaged after it was signed.")
	: s === "unknown_key" ? _("This release is signed with a key this program does not know.")
	: _("Not signed: a release up to r708, or a private build."));
R.doubtful = (s) => s === "changed" || s === "unknown_key";

// the answer of POST /api/release (or its error) -> the release's state line, and what is asked about it (null: nothing)
// where: the release's line, once it is chosen
R.release = function (r, h) {
	if (!r || r.error)
		return { "release-state": r && r.error ? T(r.error) : _("The release could not be read. Choose the release again."), ok: false };
	if (r.too_old)
		return { "release-state": _("Peter-Pon %s is too old for this program: the first release it installs is %s.", r.label,
			 r.too_old.first_release), ok: false };
	const doubt = R.doubtful(r.signature);
	return { "release-state": [_("Peter-Pon %s — every file the installation uses matches its checksum (%d files)", r.label, r.proven)]
			.concat(doubt ? [] : [". " + R.whose(r.signature)]),
		 "release-doubt": doubt ? [R.whose(r.signature)].concat(r.signature === "changed" ? [" " + _("Download it again if you did not change it.")] : []) : null,
		 ok: true };
};

// what the module's pages have of the release's languages: the one its settings name ("none": English, or the browser's), and all
R.hasLanguages = function (list, d) {
	const f = (d || {}).firmware || {}, codes = (list || []).map((l) => l.code);
	const first = codes.includes(f.pages_language) ? f.pages_language : "none";
	return { first, all: codes.filter((c) => c === first || (f.languages || []).includes(c)) };
};

// the first of the languages a reader wants (the browser's list) that is among the codes, "" none: pt-BR takes pt, every zh takes zh-cn
function pick(codes, wanted) {
	for (const w of wanted || []) {
		const c = String(w).toLowerCase(), base = c.split("-")[0];
		const hit = [c, base === "zh" ? "zh-cn" : base].find((x) => codes.includes(x));
		if (hit)
			return hit;
	}
	return "";
}

// the languages of the module's pages, on the Install panel and for the firmware file: the one they open in (English first, then the
// release's, each in its own words) and a box for each other one, those in `also` ticked. null: the release carries none
R.langForm = (list, first, also, h) => ((list || []).length ? {
	options: [{ code: "none", name: "English" }].concat(list).map((l) => h("option", { value: l.code, lang: l.code === "none" ? "en" : l.code,
		selected: l.code === first }, l.name)),
	more: list.filter((l) => l.code !== first).map((l) => h("label", {}, h("input", { type: "checkbox", value: l.code,
		checked: also.includes(l.code) }), h("span", { lang: l.code }, l.name)))
} : null);
// where: Firmware file: the file that was made
R.fwName = (home, label, codes) => (home || "") + ["peter-pon", label].concat(codes.filter((c) => c !== "none"), "sysupgrade.bin").join("-");
R.fwDone = (doc, h) => [h("h3", {}, _("The firmware file")), h("dl", { class: "kv" }, [[_("File"), h("bdi", { dir: "ltr" }, doc.file)],
	[_("Languages"), doc.languages], [_("Size"), _("%s (%d bytes)", mb(doc.size), doc.size)], ["SHA-256", h("bdi", { dir: "ltr" }, doc.sha256)]]
	.map(([k, v]) => [h("dt", {}, k), h("dd", {}, v)])), h("p", {}, [doc.made ? T(doc.made) : "", doc.made ? " " : "", T(doc.next)])];

// the plan job's end: a refusal (the script's sentence and its one command, or the program's own reason)
// where: Install: a refusal
R.refusal = function (job, h) {
	const doc = job.result || {};
	if (doc.refused)
		return { "install-refused": [doc.refused.reason ? installerSays(h, doc.refused.reason) : _("The installation was refused."),
			doc.refused.command ? cmds(h, [doc.refused.command]) : null, nothingWritten(doc.refused.reason)] };
	return { "install-refused": [job.error ? T(job.error) : _("The plan could not be made.")] };
};

const boxed = (h, v) => (v === null || v === undefined || v === "" ? shortVal(v) : h("bdi", { dir: "ltr" }, shortVal(v)));
function shortVal(v) {
	if (v === null || v === undefined || v === "")
		return _("(unset)");
	return v.length > 72 ? v.slice(0, 70) + "…" : v;
}

// the install-plan document -> the plan stage
// where: the plan
R.plan = function (doc, h) {
	const pl = doc.plan || {}, v = {};
	// a board not yet run on as a real unit: one notice above the confirmation; where the installation calls itself
	// experimental, the same sentence follows its text in that notice instead (never two)
	const ut = doc.untested ? [T(doc.untested.text), " " + _("Tell us how it went:") + " ", h("a", { href: doc.untested.link, target: "_blank",
		rel: "noopener noreferrer" }, "Discord")] : null;
	const exp = doc.experimental && doc.experimental_text ? installerSays(h, doc.experimental_text) : null;
	v.experimental = exp && ut ? exp.concat([h("br", {})], ut) : exp;
	v.untested = exp ? null : ut;
	const rv = doc.revisions || {};
	v.revisions = !rv.running || !rv.offered_is ? null
		: rv.offered_is === "same" ? (doc.copy
			? _("Peter-Pon %s runs now, and this is the same release: the firmware copies the running one into the other image.", rv.running)
			: _("Peter-Pon %s runs now, and this is the same release: it will be installed again.", rv.running))
		: rv.offered_is === "older" ? _("Peter-Pon %s runs now. This release, %s, is older than the one running.", rv.running, rv.offered)
		: _("Peter-Pon %s runs now. This release, %s, is newer.", rv.running, rv.offered);
	const rl = doc.release || {};
	v["plan:release"] = rl.label ? ["Peter-Pon " + rl.label + ". " + R.whose(rl.signature)] : null;
	// one line per write, in the order the run makes them, each naming what that image holds then (the program's plan words)
	const items = (doc.writes || []).map((w) => h("li", {}, T(w)));
	v["plan:flash"] = items.length ? items : [h("li", {}, _("nothing"))];
	// the boot settings that CHANGE (a long value: "rewritten", both values on demand); the others in one line
	const env = pl.boot_settings || [];
	const changes = env.filter((b) => b.now !== b.to || (b.now === null && b.to === null));
	const same = env.length - changes.length;
	const long = (x) => typeof x === "string" && x.length > 48;
	const rows = changes.map((b) => h("tr", {}, h("td", {}, h("bdi", { dir: "ltr" }, b.key)), h("td", {},
		b.now === null && b.to === null ? _("this module's own (its value is not shown)")
			: long(b.now) || long(b.to) ? [_("rewritten"), h("details", {}, h("summary", {}, _("show both values")),
				h("span", {}, _("now:")), h("span", { class: "mono", dir: "ltr" }, b.now === null || b.now === "" ? _("(unset)") : b.now),
				h("span", {}, _("then:")), h("span", { class: "mono", dir: "ltr" }, b.to))]
			: [boxed(h, b.now), arrow(), h("span", { class: "to" }, boxed(h, b.to))])));
	// then the program's own steps after the script (the image switch), in the order they happen
	for (const b of doc.boot_settings_after || [])
		rows.push(h("tr", {}, h("td", {}, h("bdi", { dir: "ltr" }, b.key)), h("td", {}, [boxed(h, b.now), arrow(), h("span", { class: "to" }, boxed(h, b.to)),
			h("span", { class: "by" }, " " + _("by the image switch (step %d)", b.step))])));
	if (same)
		rows.push(h("tr", {}, h("td", {}, ""), h("td", {}, (rows.length ? _("%d other boot settings stay as they are.", same)
			: _("All %d boot settings stay as they are.", same)))));
	v["plan:env"] = rows.length ? rows : [h("tr", {}, h("td", {}, _("none")), h("td", {}, _("no boot setting is written")))];
	v["plan:settings"] = doc.settings ? T(doc.settings) : _("Not stated.");
	// the image that starts next once every step ran (the program's, after the switch it adds; else the script's)
	const nbName = doc.next_boot || (pl.next_boot && pl.next_boot.name) || "";
	const sw = doc.situation === "switch", next = nbName ? slotWords(nbName) : "";
	const runs = slotWords(((doc.slot || {}).current) || "");
	const nb = !next ? _("Which image starts next is not stated.") : next === "linux" ? _("The new firmware starts at the next restart.")
		: upper(_("%s starts at the next restart.", next));
	const who = sw ? _("The module keeps running %s until it restarts. Restart it when you want %s to start.", runs, next)
		: pl.restart === "script" || pl.restart === "user" ? _("The module restarts by itself after the write.")
		: _("The module is not restarted. Restart it when you want that image to start.");
	const addr = pl.address ? _("It will answer on %s.", pl.address) : _("It keeps the address it has now.");
	v["plan:next"] = [nb + " " + who + " " + addr];
	// the way back: the switch's is the same action again; a note that comes first holds what the command cannot bring back
	const undo = cmds(h, pl.undo);
	const back = doc.back_switch ? [_("Use \"Switch image…\" again to return to %s.", slotWords(doc.back_switch))]
		: doc.back_none ? [_("None needed: %s still starts next.", slotWords(doc.back_none))] : null;
	v["plan:undo"] = sw ? _("Use \"Switch image…\" again to return to %s.", runs)
		: back ? back.concat(doc.way_back_note ? [h("br", {}), T(doc.way_back_note)] : [])
		: doc.way_back_first ? [T(doc.way_back_first)].concat(undo.length ? [h("br", {})].concat(undo) : [])
		: (undo.length ? undo : [pl.mode === "upgrade" ? _("None: this image is overwritten in place.") : _("The installer names no way back.")])
			.concat(doc.way_back_note ? [h("br", {}), T(doc.way_back_note)] : []);
	// the backup: made now, or made earlier and verified (the installation's facts), or none (none required, none asked for)
	const bk = doc.backup, fb = ((doc.facts || {}).backup) || {}, sa = doc.settings_archive;
	v["plan:backup"] = (bk && bk.files ? _("Backup: %d files in %s, each verified on the module.", bk.files.length, bk.folder)
		: fb.complete && fb.required > 0 ? _("Backup: made earlier and verified on the module.")
		: _("Backup: none made.")) + (sa ? " " + _("Saved settings: %d files, %s.", sa.members, sa.file) : "");
	v.steps = R.steps(R.allSteps(doc), [], h)["steps"];
	return v;
};

// the plan's steps and the steps after the script (their records' ids: then:<id>), in order
R.allSteps = function (doc) {
	return ((doc.plan || {}).steps || []).concat((doc.sequence || []).map((q) => ({ id: "then:" + q.id, text: q.text, done: false })));
};

// the plan's steps and the step records so far -> the run's step list (each li: run → ok | fail, done ones ticked at once)
R.steps = function (planSteps, records, h) {
	const state = {};
	for (const r of records || [])
		if (r && r.id)
			state[r.id] = r.state;
	const items = [];
	for (const s of planSteps || []) {
		const st = state[s.id];
		const cls = st === "failed" ? "fail" : st === "done" || (s.done && !st) ? "ok" : st === "start" ? "run" : null;
		items.push(h("li", { class: cls }, h("span", {}, T(s.text) + (s.done && !st ? " " + _("Found done already.") : ""))));
	}
	// (a record of a check made before the plan, such as install.sh's image test, has no words in it and no line here)
	return { steps: items };
};

// a running job's live state -> the run stage's step list while it runs (its progress box: R.progress)
R.live = (planSteps, live, h) => R.steps(planSteps, (live && live.steps) || [], h);

// how far a job is (its "bar", the program's numbers and words) -> the progress box, null before there is one. width: the fill's,
// in percent; say: what a screen reader is told, which changes with the step and when the module is waited for, not every second
// where: the progress box
R.progress = function (b) {
	if (!b)
		return null;
	const waits = b.still_s !== null;
	const title = label(b.title), detail = String(b.detail || "").split(" · ").map(label).join(" · ");
	const say = [title + (waits ? "." : ""), waits ? _("Waiting for the module.") : "", b.note ? _("The time for this step is nearly over.") : ""]
		.filter(Boolean).join(" ");
	return { title, time: clock(b.elapsed_s), detail, note: b.note ? T(b.note) : "", fixed: b.fixed ? T(b.fixed) : "", say: plain(say),
		 width: b.permille / 10, value: Math.floor(b.permille / 10), valuetext: plain(title + (detail ? ", " + detail : "")),
		 stop: b.can_stop === true, cls: b.state !== "running" ? b.state : [b.moving ? "moving" : "", waits ? "waits" : ""].filter(Boolean).join(" ") };
};

// the install run's end (its job) -> the run stage's end: its lead by the end's state (complete · stopped · the connection lost,
// when the power line stays), the steps, and the notice
// where: the installation's end
R.runEnd = function (planSteps, job, h) {
	const doc = Object.assign({}, job.result || {});
	// the steps after the script, as they went (their records' ids then:<id>)
	doc.steps = (doc.steps || []).concat((doc.later || []).map((l) => ({ id: "then:" + l.id, state: l.state })));
	const v = R.steps(planSteps, doc.steps, h);
	v.lost = null;
	v["run-end"] = null;
	v["run-actions"] = false;
	const end = doc.end || {}, sw = doc.situation === "switch";
	const stopped = h("div", { class: "actions" }, h("button", { type: "button", "data-do": "look" }, _("Check the module")),
		h("button", { type: "button", class: "quiet", "data-do": "to-module" }, _("Back")));
	v["install-lead"] = sw ? _("The image switch stopped.") : _("The installation stopped.");
	v.power = false;
	if (doc.lost && doc.lost_before_writing) {
		// lost before the script wrote anything, on the vendor's firmware: what usually cuts it there, and nothing to undo
		v.lost = [job.error ? T(job.error) : _("The connection was lost before anything was written."),
			h("div", { class: "actions" }, h("button", { type: "button", "data-do": "look" }, _("Check the module")))];
	} else if (doc.lost) {
		// the last step the run reported, in the plan's words (its record: "<id> <state>")
		const id = String(doc.last_step || "").split(" ")[0];
		const st = (planSteps || []).find((s) => s.id === id);
		const undo = cmds(h, doc.undo);
		v["install-lead"] = _("The connection to the module was lost.");
		v.power = true;
		v.lost = [_("The connection to the module was lost during the installation.") + " " + (st ? _("Last step reported:") + " " + T(st.text)
			: _("No step was reported.")) + " " + _("The module may still finish or stop by itself; this program writes nothing more. " +
			"Do not power off the module. When it answers again, check it."),
		undo.length ? [h("br", {}), _("The way back the plan names:"), h("br", {}), undo] : null,
		h("div", { class: "actions" }, h("button", { type: "button", "data-do": "look" }, _("Check the module")))];
	} else if (doc.refused) {
		v["run-end"] = [installerSays(h, doc.refused.reason), doc.refused.command ? [h("br", {}), cmds(h, [doc.refused.command])] : null,
			nothingWritten(doc.refused.reason), stopped];
	} else if (job.rc !== 0) {
		if (!doc.end || end.rc === 0 || end.rc === null) /* the installation ended well, or its last record was cut by the restart; what failed is after it (the module's answer, or a
						     * step after the script — the switch back among them: the script's way back is what is true) */
			v["run-end"] = [h("span", { class: "lines" }, job.error ? T(job.error) : _("The module did not come back as the plan says.")),
				end.back ? h("p", {}, _("The way back:"), h("br", {}), cmds(h, [end.back])) : null, stopped];
		else                                        /* one line each: what happened · the module now · what to do · the way back */
			v["run-end"] = [h("p", {}, end.heading || end.error ? installerSays(h, [end.heading, end.error].filter(Boolean).map(sentence).join(" "))
				: _("The installation stopped.")),
				end.now ? h("p", {}, _("Now:") + " " + (L.code === "en" ? end.now : whole(end.now))) : null,
				end.next ? h("p", {}, _("Next:") + " " + (L.code === "en" ? end.next : whole(end.next))) : null,
				end.back ? h("p", {}, _("The way back:"), h("br", {}), cmds(h, [end.back])) : null, stopped];
	} else {
		v["install-lead"] = sw ? _("The image switch is complete.") : _("The installation is complete.");
		v["run-actions"] = true;
		const lang = (doc.later || []).find((l) => l.id === "language" && l.state === "failed");
		if (lang)                                   // (the one step whose failure leaves the installation complete)
			v["run-end"] = [T(lang.text)];
	}
	return v;
};

// the set-up document's state -> the set-up form's hints (non-private values as "now …", private ones set / not set only)
// where: Set up: what the module holds now
R.setupState = function (st, h) {
	const s = (st && st.settings) || {}, v = {};
	const now = (k) => (s[k] && s[k].set === true && !s[k].private && s[k].value ? _("now %s", s[k].value)
		: s[k] && s[k].set === false ? _("now not set") : "");
	v["now:ipaddr"] = now("address");
	v["now:netmask"] = now("netmask");
	v["now:gateway"] = now("gateway");
	v["now:dns"] = now("dns");
	for (const k of ["nSerial", "ploam_password", "omci_loid", "omci_lpwd", "macaddr"]) {
		const it = s[SETUP_KEYS[k][0]];
		const set = it && it.set === true;
		v["state:" + k] = { text: it && it.set === null ? _("not read") : set ? _("set") : _("not set"), cls: set ? "hint state set" : "hint state" };
	}
	const cur = s.model && s.model.set === true && !s.model.private ? s.model.value : null;
	const models = (st && st.models) || [];
	const curLabel = cur ? ((models.find((m) => m.name === cur) || {}).label || cur) : null;
	v.models = [h("option", { value: "" }, cur ? _("as it is now: %s", curLabel) : _("as it is now (not set)"))]
		.concat(models.map((m) => h("option", { value: m.name }, m.label || m.name)));
	return v;
};

// a refusal's reason without the setting's internal path ("gpon.onu.nSerial: ") or the value's placeholder ('"(the value given)" is')
function reasonOnly(r) {
	return String(r).replace(/^[a-z_]+\.[a-z_]+\.[A-Za-z_]+: /, "").replace(/^"\(the value given\)" is /, "");
}

// the set-up job's end -> the refusal (the field and the reason, never the value), the move, each setting's read-back
// where: Set up: the result
R.setupResult = function (job, h) {
	const doc = job.result || {}, a = doc.apply || {}, v = { "setup-refused": null, "setup-moved": null, "setup-result": null };
	if (a.refused && a.refused.length) {
		v["setup-refused"] = a.refused.map((r) => {
			const why = T(reasonOnly(r.reason || "refused")), what = API_LABEL[r.key] ? named(r.key) : _("A value");
			return h("div", {}, why.includes(EN) ? _("%s: the module refuses this value. Its own message, in English:", what) + " " + why
				: what + ": " + why);
		}).concat([_("Nothing was stored.")]);
		return v;
	}
	if (job.rc !== 0 && !a.changed) {
		v["setup-refused"] = [job.error ? T(job.error) : _("The set-up did not run.")];
		return v;
	}
	if (a.moved)
		v["setup-moved"] = a.reconnected ? _("The module now answers on %s.", host(a.address)) : T(job.error);
	else if (job.rc !== 0 && job.error)
		v["setup-moved"] = T(job.error);
	const rb = a.readback || {};
	const opt = (k) => ((((a.before || {}).settings || {})[k]) || {}).option;
	v["setup-result"] = (a.changed || []).map((k) => {
		const o = opt(k);
		const word = k === "root_password" ? _("set") : !o || !(o in rb) ? _("stored") : rb[o] === "same" ? _("stored and read back")
			: _("stored, but it reads back differently");
		return h("li", { class: rb[o] === "differs" ? "fail" : "ok" }, h("span", {}, named(k) + ": " + word));
	});
	return v;
};

// the password this login has after a set-up: the new one once the module took it, whatever a later step did; else null (as before)
R.newPassword = (job, login, values) => login === "root" && (((job.result || {}).apply || {}).password_set) ? values.root_password : null;

// what the session did -> the Done panel
// where: Done
R.done = function (s, h) {
	const v = {};
	const where = host(s.address) || s.address || _("its address");
	v["done-lead"] = s.revision ? _("The module runs Peter-Pon %s and answers on %s.", s.revision, where)
		: _("The module answers on %s.", where);
	const w = [];
	const pl = (s.plan && s.plan.plan) || null;
	if (pl && s.installed) {
		for (const f of pl.flash || [])
			if (f.write !== false)
				w.push(slotWords(f.region));
		const keys = (pl.boot_settings || []).map((b) => b.key);
		if (keys.length)
			w.push(keys.length === 1 ? _("boot setting %s", keys[0]) : _("boot settings %s", keys.join(", ")));
	}
	// the steps after the installation, as short nouns
	const im = (s.plan && s.plan.images) || {}, fs = s.plan && s.plan.situation === "free_slot";
	const LATER = { settings: _("settings carried from %s", slotWords(im.running || "")),
		copy: _("copied to %s", slotWords((fs ? im.running : im.other) || "")),
		language: _("language of the module's pages"),
		switch: _("next start set to %s", slotWords(((s.plan || {}).switch_to) || im.running || "")) };
	for (const l of s.later || [])
		if (l.state === "done")
			w.push(LATER[l.id] || label(l.text));
	if (s.installed && s.plan && s.plan.built)
		w.push(_("languages: %s", s.plan.built.languages));
	for (const k of s.setupChanged || [])
		w.push(named(k));
	v["done:written"] = w.length ? w.join("; ") : _("nothing");
	const bk = s.plan && s.plan.backup, fb = ((((s.plan || {}).facts) || {}).backup) || {}, sa = s.plan && s.plan.settings_archive;
	v["done:backup"] = (bk && bk.files ? _("%d files in %s", bk.files.length, bk.folder) : fb.complete && fb.required > 0
		? _("made earlier and verified on the module") : _("none made")) + (sa ? "; " + _("saved settings %s", sa.file) : "");
	const undo = pl && s.installed ? cmds(h, pl.undo) : [];
	const first = s.installed && s.plan && s.plan.way_back_first ? [T(s.plan.way_back_first), h("br", {})] : [];
	const note = s.installed && s.plan && s.plan.way_back_note ? [h("br", {}), sentence(s.plan.way_back_note)] : [];
	const sw = s.installed && s.plan && s.plan.situation === "switch";
	// both images written and the copy done: the same release in both, the firmware that ran before only in the backup
	const both = s.installed && s.plan && (s.plan.choice || {}).where === "both" &&
		(s.later || []).some((l) => l.id === "copy" && l.state === "done");
	const backed = (bk && bk.files) || (fb.complete && fb.required > 0);
	v["done:undo"] = sw ? _("Use \"Switch image…\" again to return to %s.", slotWords(((s.plan.slot || {}).current) || ""))
		: both ? _("Both images hold Peter-Pon %s.", s.revision || (s.plan.release || {}).label || "?") + " " +
			(backed ? _("The firmware that ran before is in the backup folder.") : _("The firmware that ran before was not backed up."))
		: s.installed && s.plan && s.plan.back_switch ? _("Use \"Switch image…\" again to return to %s.", slotWords(s.plan.back_switch))
		: s.installed && s.plan && s.plan.back_none ? _("None needed: %s still starts next.", slotWords(s.plan.back_none))
		: first.concat(undo.length ? undo : ["—"]).concat(note);
	v["open-module"] = host(s.address) ? "http://" + (host(s.address).includes(":") ? "[" + host(s.address) + "]" : host(s.address)) + "/" : null;
	return v;
};

// the About document (GET /api/about: the facts the build gathered from the files that own them) -> the About panel. The
// people are drawn as the firmware's own About page draws them: a name as given, a GitHub handle a link to its profile, any
// other handle text with its service after it, a name with its own page a link to that page
// where: About
R.about = function (d, h) {
	const v = {}, ln = d.links || {}, vias = d.vias || {};
	const called = (n) => (L.code === "en" ? n : value(n));
	const out = (href, kids) => h("a", { href, target: "_blank", rel: "noopener noreferrer" }, kids);
	v["about:lead"] = [h("p", {}, _("%s, for %s on %s processors.", d.program + " " + d.version, d.system, d.processor) +
		(d.host_untested ? " " + _("It has not yet been tested on a real %s.", d.host_untested.computer) : "")),
		d.what ? h("p", {}, T(d.what)) : null];
	v["about:parts"] = [h("dt", {}, d.program + " " + d.version), h("dd", {}, _("this program — %s", d.licence))].concat((d.parts || []).map((p) =>
		[h("dt", {}, p.name + " " + p.version), h("dd", {}, p.licence + (p.role ? " — " + label(p.role) : ""))]).flat());
	v["about:links"] = [[_("Source code"), ln.repo, _("the project's public repository: the firmware and this program")],
		[_("Report a problem"), ln.issues, _("the repository's issues")], ["Discord", ln.discord, label(ln.discord_words)]]
		.filter((l) => l[1]).map((l) => h("li", {}, out(l[1], l[0]), l[2] ? [" — ", h("small", {}, l[2])] : null));
	v["about:credits"] = (d.credits || []).map((c) => h("li", {}, c.url ? out(c.url, h("b", {}, called(c.name))) : h("b", {}, called(c.name)),
		" — " + label(c.text)));
	const handle = (p) => [p.via === "gh" ? out("https://github.com/" + p.handle, "@" + p.handle) : "@" + p.handle,
		h("small", { class: "via" }, vias[p.via] || p.via)];
	const who = (p) => h("span", { class: "who", dir: "ltr" }, !p.handle ? p.name : !p.name ? handle(p)
		: [p.page ? out(p.page, p.name) : p.name, " ("].concat(handle(p), [")"]));
	v["about:thanks"] = (d.thanks || []).map((g) => h("li", {}, h("b", {}, label(g.title)), " — " + label(g.lead) + " ",
		g.people.map((p, i) => (i ? [", ", who(p)] : who(p)))));
	v["about:licence"] = _("%s is free software under %s. The libraries it is built with keep their own licences; each text below " +
		"travels with the program.", d.program, d.licence);
	v["about:licences"] = (d.licences || []).map((l) => h("details", {}, h("summary", {}, l.name), h("pre", { lang: "en", dir: "ltr" }, l.text)));
	v.discord = ln.discord || null;
	return v;
};

// the About document -> the rail's Discord link, and the Connect page's line when this build's host has not been run on a real one
// where: Connect
R.hostNote = function (d) {
	const u = d.host_untested;
	return { discord: (d.links || {}).discord || null,
		 "host-note": u ? _("Note: this %s build has not yet been tested on a real %s.", u.system, u.computer) : null };
};

// ---------------------------------------------------------------------------------------------------- for the tests
if (typeof module !== "undefined" && module.exports)
	module.exports = { makeH, R, SETUP_KEYS, host, clock, pick, boot, setLanguage, T, label, plain, textNodes, _ };

// ---------------------------------------------------------------------------------------------------- the wiring (browser)
if (typeof document !== "undefined" && typeof window !== "undefined" && !window.PONF_PREVIEW)
	document.addEventListener("DOMContentLoaded", () => boot(document));

// where: the pages
const GONE = N_("ponfigurator is no longer running. Start it again and open the address it prints.");
const EACH_KEEPS = N_("Only what you fill in is changed. An empty field leaves that setting as it is.");

// boot(doc[, offline]): wire the page; offline (a preview of the renderers, no program behind it) asks the API nothing.
// -> {apply, show, stage}: what puts a view into the page and moves between the panels
function boot(doc, offline) {
	const h = makeH(doc);
	const $ = (sel) => doc.querySelector(sel);
	const $$ = (sel) => Array.from(doc.querySelectorAll(sel));
	const S = { panel: "connect", done: new Set(), detect: null, release: null, planJob: 0, plan: null, installed: false,
		    setupChanged: [], revision: "", address: "", lang: {}, has: { first: "none", all: [] } };

	// a view's value into its hook: text, nodes, {text, cls}, or null (hidden)
	const HOOK = {
		"f:board": '[data-f="board"]', "f:flash": '[data-f="flash"]', "f:firmware": '[data-f="firmware"]', slots: "[data-slots]",
		"plan:settings": '[data-plan="settings"]', "setup-lead": "[data-setup-lead]",
		"f:identity": '[data-f="identity"]', "f:hostkey": '[data-f="hostkey"]',
		"fw-refused": "[data-fw-refused]", "fw-done": "[data-fw-done]",
		"install-refused": "[data-install-refused]", experimental: "[data-experimental]", revisions: "[data-revisions]",
		"plan:flash": '[data-plan="flash"]', "plan:env": '[data-plan="env"]', "plan:next": '[data-plan="next"]',
		"plan:undo": '[data-plan="undo"]', "plan:backup": '[data-plan="backup"]', "plan:release": '[data-plan="release"]', steps: "[data-steps]",
		lost: "[data-lost]", "run-end": "[data-run-end]", "setup-refused": "[data-setup-refused]",
		"setup-moved": "[data-setup-moved]", "setup-result": "[data-setup-result]", "done-lead": "[data-done-lead]",
		"done:written": '[data-done="written"]', "done:backup": '[data-done="backup"]', "done:undo": '[data-done="undo"]',
		"about:lead": '[data-about="lead"]', "about:parts": '[data-about="parts"]', "about:links": '[data-about="links"]',
		"about:credits": '[data-about="credits"]', "about:thanks": '[data-about="thanks"]', "about:licence": '[data-about="licence"]',
		"about:licences": '[data-about="licences"]', "install-lead": "[data-install-lead]", "install-title": "[data-install-title]",
		untested: "[data-untested]", "host-note": "[data-host-note]", "connect-error": "[data-connect-error]",
		"backup-hint": "[data-backup-hint]", "pass-match": "[data-pass-match]", "write-label": '[data-do="write"]',
		where: "[data-where]"
	};
	function put(el, val) {
		if (!el)
			return;
		if (val === null || val === undefined) {
			el.hidden = true;
			el.replaceChildren();
			return;
		}
		el.hidden = false;
		if (typeof val === "string")
			el.replaceChildren(...textNodes(doc, val));
		else if (Array.isArray(val))
			el.replaceChildren(...val.flat(Infinity).filter((x) => x !== null && x !== false && x !== undefined)
				.map((x) => (typeof x === "string" ? textNodes(doc, x) : x)).flat());
		else if (val.text !== undefined) {
			el.replaceChildren(...textNodes(doc, val.text));
			if (val.cls)
				el.className = val.cls;
		} else
			el.replaceChildren(val);
	}
	// a view, or the function that makes it: that one is asked again for what it drew when the language changes
	const drawn = new Map();
	function apply(view) {
		const f = typeof view === "function" ? view : null;
		if (f)
			view = f();
		for (const k of Object.keys(view))
			drawn.set(k, f);
		place(view);
	}
	function place(view) {
		for (const k of Object.keys(view)) {
			if (HOOK[k])
				put($(HOOK[k]), view[k]);
			else if (k.startsWith("now:"))
				put($('[data-now="' + k.slice(4) + '"]'), view[k]);
			else if (k.startsWith("state:"))
				put($('[data-state="' + k.slice(6) + '"]'), view[k]);
		}
		if (view["release-state"] !== undefined)            // (the Install panel's and the firmware file's: one release)
			for (const el of $$("[data-release-state]"))
				put(el, view["release-state"]);
		if (view["release-doubt"] !== undefined)
			for (const el of $$("[data-release-doubt]"))
				put(el, view["release-doubt"]);
		if (view.verdict !== undefined) {
			const p = $("[data-verdict]");
			const why = $("[data-verdict-why]");
			put(why, view["verdict-why"]);
			p.replaceChildren(...textNodes(doc, view.verdict), why);
		}
		if (view.actions)
			for (const a of ["to-install", "to-setup", "to-upgrade", "to-switch"])
				$('[data-do="' + a + '"]').hidden = !view.actions.includes(a);
		if (view.models) {
			const now = $("#s-model").value;
			$("#s-model").replaceChildren(...view.models);
			$("#s-model").value = now;
		}
		if (view["run-actions"] !== undefined)
			$("[data-run-actions]").hidden = !view["run-actions"];
		if (view.power !== undefined)
			$("[data-power]").hidden = !view.power;
		if (view.discord !== undefined) {
			const a = $("[data-discord]");
			a.hidden = !view.discord;
			if (view.discord)
				a.setAttribute("href", view.discord);
			else
				a.removeAttribute("href");
		}
		if (view["open-module"] !== undefined) {
			const a = $("[data-open-module]");
			a.hidden = !view["open-module"];
			if (view["open-module"])
				a.setAttribute("href", view["open-module"]);
			else
				a.removeAttribute("href");
		}
	}

	// ---- the language: the page's own texts as page.html has them, each with the nodes it is now
	const fixedText = [], fixedAttr = [];
	(function walk(e) {
		for (const n of Array.from(e.childNodes)) {
			if (n.nodeType === 3 && /[A-Za-z]/.test(n.nodeValue)) {
				const m = /^(\s*)([\s\S]*?)(\s*)$/.exec(n.nodeValue);
				fixedText.push({ key: m[2].replace(/\s+/g, " "), before: m[1], after: m[3], nodes: [n] });
			} else if (n.nodeType === 1 && !["SCRIPT", "STYLE", "svg"].includes(n.nodeName) && n.getAttribute("translate") !== "no") {
				if (n.getAttribute("aria-label"))
					fixedAttr.push([n, n.getAttribute("aria-label")]);
				walk(n);
			}
		}
	})(doc.body);
	const reveal = (b) => put(b, doc.getElementById(b.dataset.reveal).type === "password" ? _("Show") : _("Hide"));
	function redraw() {
		doc.documentElement.lang = L.code === "zh-cn" ? "zh-CN" : L.code;
		doc.documentElement.dir = L.rtl ? "rtl" : "ltr";
		for (const t of fixedText) {
			if (!t.nodes[0].parentNode)
				continue;                       // (another text stands there now)
			const to = textNodes(doc, t.before + _(t.key) + t.after);
			t.nodes[0].before(...to);
			t.nodes.forEach((n) => n.remove());
			t.nodes = to;
		}
		for (const [n, key] of fixedAttr)
			n.setAttribute("aria-label", plain(_(key)));
		for (const f of new Set(drawn.values())) {
			const view = f ? f() : {};
			place(Object.fromEntries(Object.entries(view).filter(([k]) => drawn.get(k) === f)));
		}
		$$("[data-reveal]").forEach(reveal);
		choicesDraw();
		progress(S.bar);
	}
	const texts = {};
	async function useLanguage(code) {
		try {
			for (const c of code === "en" ? [] : ["keys", code])
				texts[c] = texts[c] || await fetch("/i18n/" + c + ".json", { credentials: "same-origin" }).then((r) => {
					if (!r.ok)
						throw new Error("status " + r.status);
					return r.json();
				});
			setLanguage(code, texts.keys, texts[code]);
		} catch (e) {
			console.error(e);
			setLanguage("en");
		}
		$("#language").value = L.code;
		redraw();
	}
	function languages(list) {
		$("[data-language-row]").hidden = !list.length;
		if (!list.length)
			return;
		const all = [{ code: "en", name: "English" }].concat(list), codes = all.map((l) => l.code), kept = KEEP.get("language");
		$("#language").replaceChildren(...all.map((l) => h("option", { value: l.code, lang: l.code }, l.name)));
		useLanguage(codes.includes(kept) ? kept : pick(codes, window.navigator.languages) || "en");
	}

	// ---- moving between panels: one open at a time; the rail says where, ticks the ones done
	const ORDER = ["connect", "module", "install", "setup", "done"];
	function show(name) {
		S.panel = name;
		for (const p of $$("[data-panel]"))
			p.hidden = p.dataset.panel !== name;
		for (const li of $$("[data-rail]")) {
			li.classList.toggle("now", li.dataset.rail === name);
			li.classList.toggle("done", S.done.has(li.dataset.rail) && li.dataset.rail !== name);
		}
		apply({ where: S.address ? host(S.address) || S.address : null });
	}
	function stage(name) {
		// the switch alone has its own title and button; the run's lead and the power line follow its end (R.runEnd)
		const sw = name !== "choose" && !!(S.plan && S.plan.situation === "switch");
		for (const s of $$("[data-stage]"))
			s.hidden = s.dataset.stage !== name;
		// where: Install
		apply(() => ({ "install-title": sw ? _("Switch image") : _("Install"), "write-label": sw ? _("Switch image") : _("Write to the module") }));
		apply(() => ({ "install-lead": name === "choose" ? _("Choose the release you downloaded. The program checks every file in it before use.")
			: name === "plan" ? _("Review the plan below. Nothing on the module has been changed yet.")
			: sw ? _("The image switch is running.") : _("The installation is running.") }));
		$("[data-power]").hidden = true;
	}
	function busy(btn, on) {
		btn.classList.toggle("busy", on);
		btn.disabled = on;
	}

	// ---- the API
	async function call(method, path, body, headers) {
		const o = { method, headers: Object.assign({}, headers || {}), credentials: "same-origin", cache: "no-store" };
		if (body !== undefined) {
			if (body instanceof Blob)
				o.body = body;
			else {
				o.headers["Content-Type"] = "application/json";
				o.body = JSON.stringify(body);
			}
		}
		const r = await fetch(path, o);
		let j = null;
		try {
			j = await r.json();
		} catch (e) {
			j = { error: N_("Unexpected local error (status %d).").replace("%d", r.status) };
		}
		return { status: r.status, j: j || {} };
	}
	function creds() {
		return { address: S.address || $("#c-address").value.trim(), login: $("#c-login").value.trim() || "root",
			 password: $("#c-password").value };
	}
	// the progress box, put where the job was started and filled from each answer. A text is written only when it changed, and
	// the box is never built again: its stripe keeps moving, and a screen reader hears what changed
	const P = $("[data-progress]");
	function progress(b) {
		S.bar = b;
		const v = R.progress(b);
		P.hidden = !v;
		if (!v)
			return;
		P.className = "progress " + v.cls;
		for (const el of P.querySelectorAll("[data-p]"))
			if (el.textContent !== plain(v[el.dataset.p]))
				el.replaceChildren(...textNodes(doc, v[el.dataset.p]));
		P.querySelector(".stop").hidden = !v.stop;
		P.querySelector(".fill").style.width = v.width + "%";
		const bar = P.querySelector('[role="progressbar"]');
		bar.setAttribute("aria-valuenow", v.value);
		bar.setAttribute("aria-valuetext", v.valuetext);
	}
	async function poll(id, at, onLive) {
		$('[data-progress-at="' + at + '"]').append(P);
		S.job = id;
		const at0 = window.scrollY;
		const pause = (ms) => new Promise((r) => setTimeout(r, ms));
		let steps = [], first = true, unanswered = 0;
		for (;;) {
			const j = await call("GET", "/api/job?id=" + id).then((a) => a.j, () => ({}));
			if (!j.state) {
				// one answer that did not come is asked for again; five in a row: the program has ended, nothing here moves any more,
				// and a run is one this page no longer follows
				if (++unanswered < 5) {
					await pause(1000);
					continue;
				}
				progress(null);
				return { state: "done", rc: 1, error: GONE,
					 result: at === "run" ? { lost: true, steps, last_step: (steps.slice(-1)[0] || {}).id, undo: (S.plan.plan || {}).undo } : null };
			}
			unanswered = 0;
			steps = (j.live || {}).steps || steps;
			progress(j.state !== "done" || at === "run" ? j.bar : null);
			if (first && !P.hidden && window.scrollY === at0)     // (once, and not under a reader who has moved the page since)
				P.scrollIntoView({ block: "nearest" });
			first = false;
			if (j.state === "done")
				return j;
			if (onLive)
				onLive(j);
			await pause(700);
		}
	}

	// ---- 1 connect
	async function detect(btn) {
		const c = creds();
		c.address = $("#c-address").value.trim();
		apply({ "connect-error": null });
		if (!c.address) {
			apply(() => ({ "connect-error": _("Give the module's address.") }));
			return;
		}
		busy(btn, true);
		try {
			const { j } = await call("POST", "/api/detect", c);
			if (j.rc !== 0 || !j.detect) {
				apply(() => ({ "connect-error": j.error ? T(j.error) : _("The module did not answer.") }));
				return;
			}
			S.address = c.address;
			S.detect = j.detect;
			S.revision = (j.detect.firmware || {}).family === "peterpon" ? j.detect.firmware.revision : "";
			S.running = (j.detect.slots || {}).running || "";
			apply(() => R.module(j.detect, h));
			S.done.add("connect");
			show("module");
		} catch (e) {
			apply(() => ({ "connect-error": _(GONE) }));
		} finally {
			busy(btn, false);
		}
	}

	// ---- 3 install
	function canPlan() {
		const needBackup = S.detect && (S.detect.verdict || {}).verdict === "supported";
		$('[data-do="plan"]').disabled = !S.release || (needBackup && !$("#i-backup").value.trim());
	}
	// the release that was sent: used from now on, or (its signature does not prove it) once the user says so
	function releaseUse(anyway) {
		const o = S.offered;
		S.release = o && (!o.doubt || anyway) ? o : null;
		for (const x of $$("[data-anyway]"))
			x.checked = !!anyway;
		backupHint();
		langShow();
		fwShow();
		apply(() => ({ "fw-refused": S.release && !(S.release.languages || []).length
			? _("This release has no language that can be added to its firmware file.") : null }));
		canPlan();
	}
	async function upload(file) {
		S.release = S.offered = null;
		canPlan();
		apply({ "release-doubt": null });
		for (const x of $$("[data-anyway-row]"))
			x.hidden = true;
		langShow();
		apply({ "install-refused": null, "fw-refused": null, "fw-done": null });
		fwShow();
		if (!file)
			return;
		apply(() => ({ "release-state": _("Checking %s …", file.name) }));
		try {
			const { j } = await call("POST", "/api/release", file, { "Content-Type": "application/octet-stream",
										"X-Ponf-Filename": encodeURIComponent(file.name) });
			apply(() => R.release(j, h));
			S.offered = R.release(j, h).ok ? { id: j.release_id, label: j.label, languages: j.languages, doubt: R.doubtful(j.signature) } : null;
			for (const x of $$("[data-anyway-row]"))
				x.hidden = !(S.offered && S.offered.doubt);
			releaseUse(false);
		} catch (e) {
			console.error(e);
			const what = [N_("The release did not reach the program."), N_("If ponfigurator still runs, choose the release again.")];
			apply(() => R.release({ error: what[0].slice(0, -1) + ": " + sentence(e.message || e) + " " + what[1] }, h));
		}
		canPlan();
	}
	// the Where / Then start from / carry blocks: only what this module offers; Then start from and carry go with "the other image"
	function choicesDraw() {
		if (!S.choices)
			return;
		const v = R.choices(S.detect || {}, h), was = ["where", "start"].map((n) => [n, picked(n)]);
		S.carryOffered = v.carry;
		put($("[data-where-choices]"), v.where || []);
		$("[data-where-block]").hidden = !v.where;
		put($("[data-start-choices]"), v.start || []);
		for (const [n, x] of was)
			if (x && $('input[name="' + n + '"][value="' + x + '"]'))
				$('input[name="' + n + '"][value="' + x + '"]').checked = true;
	}
	function choicesShow() {
		put($("[data-where-choices]"), []);         // (as offered: the first of each)
		put($("[data-start-choices]"), []);
		S.choices = true;
		choicesDraw();
		$("[data-carry]").checked = true;
		choicesFollow();
		langShow();
	}
	// the languages' form of a panel: the module's own first (install), the reader's (the firmware file)
	const LANG = { install: "#i-lang", firmware: "#f-lang" };
	const langList = () => (S.release || {}).languages || [];
	const langForm = (k) => $('[data-lang-form="' + k + '"]');
	const langBoxes = (k) => Array.from(langForm(k).querySelectorAll("input:checked")).map((x) => x.value);
	const langCodes = (k) => [$(LANG[k]).value].concat(langBoxes(k));
	function langDraw(k, first, also) {
		const v = R.langForm(langList(), first, also, h);
		S.lang[k] = first;
		$(LANG[k]).replaceChildren(...(v ? v.options : []));
		langForm(k).querySelector(".choices").replaceChildren(...(v ? v.more : []));
		return !!v;
	}
	// another language for the pages: the one before stays, as a box, when the new one was a box or the module has it
	function langFollow(k) {
		const was = S.lang[k], also = langBoxes(k), now = $(LANG[k]).value;
		langDraw(k, now, also.concat(was !== now && (also.includes(now) || (k === "install" && S.has.all.includes(was))) ? [was] : []));
	}
	function langShow() {
		S.has = R.hasLanguages(langList(), S.detect);
		langForm("install").hidden = !langDraw("install", S.has.first, S.has.all);
	}
	function picked(name) {
		const r = $('input[name="' + name + '"]:checked');
		return r ? r.value : "";
	}
	function choicesFollow() {
		const other = picked("where") === "other";
		$("[data-start-block]").hidden = !other || !$("[data-start-choices]").children.length;
		$("[data-carry-row]").hidden = !(other && S.carryOffered);
		backupHint();
	}
	// what goes into the backup folder: the backup a replaced firmware requires, the saved settings, or an optional copy
	function backupHint() {
		const pp = S.detect && (S.detect.verdict || {}).verdict === "peterpon";
		// (with r708 or newer the module writes its settings along itself: no copy of them in the folder)
		const num = (r) => Number((/^r([0-9]+)/.exec(r || "") || [])[1] || 0);
		const itself = num(((S.detect || {}).firmware || {}).revision) >= 708 && num((S.release || {}).label) >= 708;
		const carry = picked("where") === "other" && S.carryOffered && $("[data-carry]").checked && !itself;
		apply(() => ({ "backup-hint": !pp ? _("Each backup gets a folder of its own there. It is the only copy of this module's calibration and " +
			"identity: keep it, and do not share it.") : carry
			? _("The saved settings go into a folder of their own there. They hold this module's identity: keep it, and do not share it.")
			: _("Optional: a copy of every flash partition, taken before the upgrade, in a folder of its own there.") }));
	}
	async function plan(btn) {
		apply({ "install-refused": null });
		busy(btn, true);
		try {
			const c = creds();
			const where = picked("where");
			const choice = where ? { where, start: where === "other" ? picked("start") : "", carry: $("[data-carry]").checked } : {};
			// what the module has is taken along by itself; only a language chosen here changes the module's setting
			const now = langCodes("install"), boxes = now.slice(1);
			if (langList().length && (now[0] !== S.has.first || (S.detect.verdict || {}).verdict !== "peterpon"))
				choice.language = now;
			else if (langList().length && boxes.join() !== S.has.all.filter((c) => c !== S.has.first).join())
				choice.languages = boxes;
			const { status, j } = await call("POST", "/api/install", Object.assign(c, { release_id: S.release.id,
												 backup: $("#i-backup").value.trim() }, choice));
			if (status !== 200) {
				apply(() => ({ "install-refused": T(j.error) }));
				return;
			}
			const job = await poll(j.job, "choose");
			if (job.rc !== 0 || !job.confirmable) {
				apply(() => R.refusal(job, h));
				return;
			}
			S.planJob = job.id;
			S.plan = job.result;
			if (job.result.backup)
				KEEP.set("backup_place", $("#i-backup").value.trim());
			apply(() => R.plan(job.result, h));
			$("[data-confirm]").checked = false;
			$('[data-do="write"]').disabled = true;
			stage("plan");
		} finally {
			busy(btn, false);
			canPlan();
		}
	}
	async function write(btn) {
		busy(btn, true);
		stage("run");
		const steps = R.allSteps(S.plan);
		progress(null);
		apply({ lost: null, "run-end": null, "run-actions": false });
		apply(() => R.steps(steps, [], h));
		const { status, j } = await call("POST", "/api/install/confirm", { job: S.planJob });
		if (status !== 200) {
			apply(() => ({ "run-end": [T(j.error)] }));
			busy(btn, false);
			return;
		}
		const job = await poll(j.job, "run", (live) => apply(() => R.live(steps, live.live, h)));
		apply(() => R.runEnd(steps, job, h));
		const doc = job.result || {};
		if (doc.lost)
			progress(null);                             /* (where it stopped is where this program lost sight of it, not the module) */
		if (job.rc === 0) {
			S.installed = true;
			S.later = doc.later || [];
			S.done.add("install");
			const now = doc.now || {};
			S.revision = (now.firmware || {}).revision || S.revision;
			S.running = ((now.slots || {}).running) || S.running;
			if (doc.restart && doc.restart.address) {
				S.address = doc.restart.address;
				$("#c-address").value = S.address;
			}
			if (doc.restart && doc.restart.empty_password) {
				$("#c-login").value = "root";
				$("#c-password").value = "";
			}
		}
		busy(btn, false);
	}

	// the switch alone: the firmware's slot switch, its plan from the firmware's slot state, one confirmation
	async function switchPlan(btn) {
		const n = ((S.detect.slots || {}).images || []).find((x) => !x.runs);
		busy(btn, true);
		try {
			const { status, j } = await call("POST", "/api/start", Object.assign(creds(), { image: n ? n.name : "" }));
			const job = status === 200 ? await poll(j.job, "module") : { rc: 2, error: j.error };
			stage("choose");
			show("install");
			if (job.rc !== 0 || !job.confirmable) {
				apply(() => R.refusal(job, h));
				return;
			}
			S.planJob = job.id;
			S.plan = job.result;
			apply(() => R.plan(job.result, h));
			$("[data-confirm]").checked = false;
			$('[data-do="write"]').disabled = true;
			stage("plan");
		} finally {
			busy(btn, false);
		}
	}

	// ---- the system's own dialog, opened by the program: the path chosen goes into the field; cancelled, the field stays
	async function browse(btn) {
		const el = doc.getElementById(btn.dataset.browse), note = btn.dataset.browse === "f-file" ? "fw-refused" : "install-refused";
		apply({ [note]: null });
		busy(btn, true);
		try {
			let a = await call("POST", "/api/dialog", { kind: btn.dataset.browse === "f-file" ? "save" : "folder", start: el.value.trim() });
			while (a.status === 200 && a.j.open) {
				await new Promise((r) => setTimeout(r, 300));
				a = await call("GET", "/api/dialog");
			}
			if (a.j.error)
				apply(() => ({ [note]: T(a.j.error) }));
			else if (a.j.path) {
				el.value = a.j.path;
				el.dispatchEvent(new Event("input"));
			}
		} catch (e) {
			apply(() => ({ [note]: _(GONE) }));
		} finally {
			busy(btn, false);
		}
	}
	// what this browser keeps for the pages (a browser that keeps nothing: they start as the first time)
	const KEEP = {
		get: (k) => { try { return window.localStorage.getItem(k) || ""; } catch (e) { return ""; } },
		set: (k, v) => { try { window.localStorage.setItem(k, v); } catch (e) { /* nothing is kept */ } }
	};

	// ---- the firmware file with languages, without a module
	function fwNamed() {
		const c = langCodes("firmware");
		$('[data-do="build"]').disabled = c.join() === "none" || !c[0];     // (English alone is the release's own file)
		if (c[0] && !S.fwNamed)
			$("#f-file").value = R.fwName(S.home, S.release.label, c);
	}
	function fwShow() {
		const codes = langList().map((x) => x.code), kept = S.lang.firmware;
		const first = codes.includes(kept) ? kept : pick(["en"].concat(codes), window.navigator.languages);
		$("[data-fw-form]").hidden = !langDraw("firmware", codes.includes(first) ? first : "none", langBoxes("firmware"));
		fwNamed();
	}
	async function build(btn) {
		apply({ "fw-refused": null, "fw-done": null });
		busy(btn, true);
		try {
			const { status, j } = await call("POST", "/api/firmware", { release_id: S.release.id, languages: langCodes("firmware"),
										   file: $("#f-file").value.trim() });
			const job = status === 200 ? await poll(j.job, "firmware") : { rc: 2, error: j.error };
			apply(() => (job.rc === 0 && job.result ? { "fw-done": R.fwDone(job.result, h) } : { "fw-refused": T(job.error) }));
		} finally {
			busy(btn, false);
		}
	}

	// ---- 4 set up
	async function setupOpen() {
		show("setup");
		const run = S.running && S.running !== "linux" ? S.running : "";
		// where: Set up
		apply(() => ({ "setup-lead": (run ? _("These settings belong to %s, the one running now.", slotWords(run))
			: _("These settings belong to the firmware that runs now.")) + " " + _(EACH_KEEPS) }));
		apply({ "setup-refused": null, "setup-moved": null, "setup-result": null });
		const { status, j } = await call("POST", "/api/setup", creds());
		if (status !== 200) {
			apply(() => ({ "setup-refused": [T(j.error)] }));
			return;
		}
		const job = await poll(j.job, "setup-open");
		if (job.rc !== 0 || !job.result) {
			apply(() => ({ "setup-refused": [job.error ? T(job.error) : _("The module's settings could not be read.")] }));
			return;
		}
		S.revision = job.result.revision || S.revision;
		apply(() => R.setupState(job.result.state, h));
	}
	function passMatch() {
		const a = $("#s-pass").value, b = $("#s-pass2").value;
		apply(() => ({ "pass-match": !a && !b ? "" : a === b ? _("The passwords match") : _("The passwords do not match") }));
		$('[data-do="apply"]').disabled = a !== b;
	}
	async function applySetup(btn) {
		const values = {};
		for (const el of $$("[data-panel=setup] [data-key]")) {
			const val = el.value.trim();
			if (val && SETUP_KEYS[el.dataset.key])
				values[SETUP_KEYS[el.dataset.key][0]] = val;
		}
		apply({ "setup-refused": null, "setup-moved": null, "setup-result": null });
		if (!Object.keys(values).length) {
			apply(() => ({ "setup-refused": [_("Nothing to change: fill in what should change.")] }));
			return;
		}
		busy(btn, true);
		try {
			const { status, j } = await call("POST", "/api/setup", Object.assign(creds(), { values }));
			if (status !== 200) {
				apply(() => ({ "setup-refused": [T(j.error)] }));
				return;
			}
			const job = await poll(j.job, "setup");
			apply(() => R.setupResult(job, h));
			const a = (job.result || {}).apply || {};
			if (a.moved && a.reconnected) {
				S.address = a.address;
				$("#c-address").value = a.address;
			}
			const pw = R.newPassword(job, creds().login, values);
			if (pw !== null)
				$("#c-password").value = pw;
			if (job.rc === 0) {
				S.setupChanged = a.changed || [];
				for (const el of $$("[data-panel=setup] input")) {
					el.value = "";
					el.dispatchEvent(new Event("input"));
				}
				passMatch();
				S.done.add("setup");
				toDone();
			}
		} finally {
			busy(btn, false);
		}
	}
	function toDone() {
		apply(() => R.done(S, h));
		S.done.add("done");
		show("done");
	}

	// ---- the buttons
	const DO = {
		detect: (b) => detect(b),
		look: () => { show("connect"); detect($('[data-do="detect"]')); },
		"to-connect": () => { S.detect = null; S.release = S.offered = null; S.plan = null; S.installed = false; S.setupChanged = []; S.address = "";
			S.done.clear(); show("connect"); },
		"to-module": () => show("module"),
		about: () => aboutOpen(),
		"about-back": () => show(S.back || "connect"),
		"to-install": () => { stage("choose"); choicesShow(); show("install"); canPlan(); },
		"to-upgrade": () => { stage("choose"); choicesShow(); show("install"); canPlan(); },
		"to-switch": (b) => switchPlan(b),
		"to-setup": () => setupOpen(),
		"to-firmware": () => { fwShow(); show("firmware"); },
		"to-start": () => show("connect"),
		build: (b) => build(b),
		plan: (b) => plan(b),
		unplan: () => stage("choose"),
		write: (b) => write(b),
		"after-run": () => (S.revision ? setupOpen() : toDone()),
		apply: (b) => applySetup(b),
		"stop-job": (b) => { b.hidden = true; call("POST", "/api/job/stop", { job: S.job }).catch(() => {}); },
		"skip-setup": () => toDone()
	};
	doc.addEventListener("click", (ev) => {
		const t = ev.target.closest("[data-do], [data-reveal], [data-browse], [data-quit]");
		if (!t)
			return;
		if (t.dataset.browse !== undefined) {
			browse(t);
			return;
		}
		if (t.dataset.reveal !== undefined) {
			const inp = doc.getElementById(t.dataset.reveal);
			inp.type = inp.type === "password" ? "text" : "password";
			reveal(t);
		} else if (t.dataset.quit !== undefined) {
			call("POST", "/api/quit", {}).finally(() => {
				for (const b of $$("button, input, select"))
					b.disabled = true;
				apply(() => ({ where: _("The program has stopped: this tab can be closed.") }));
			});
		} else if (DO[t.dataset.do] && !t.disabled)
			DO[t.dataset.do](t);
	});
	for (const b of $$("[data-reveal]")) {
		const inp = doc.getElementById(b.dataset.reveal);
		const follow = () => {
			b.hidden = !inp.value;
			if (!inp.value) {
				inp.type = "password";
				reveal(b);
			}
		};
		inp.addEventListener("input", follow);
		follow();
	}
	$("[data-carry]").addEventListener("change", backupHint);
	$("#i-release").addEventListener("change", (ev) => upload(ev.target.files[0]));
	$("#f-release").addEventListener("change", (ev) => upload(ev.target.files[0]));
	for (const x of $$("[data-anyway]"))
		x.addEventListener("change", (ev) => releaseUse(ev.target.checked));
	$("#i-lang").addEventListener("change", () => langFollow("install"));
	$("#f-lang").addEventListener("change", () => langFollow("firmware"));
	langForm("firmware").addEventListener("change", fwNamed);
	$("#f-file").addEventListener("input", (ev) => { S.fwNamed = !!ev.target.value.trim(); });
	$("#i-backup").addEventListener("input", canPlan);
	$("[data-where-choices]").addEventListener("change", choicesFollow);
	$("[data-confirm]").addEventListener("change", (ev) => { $('[data-do="write"]').disabled = !ev.target.checked; });
	$("#language").addEventListener("change", (ev) => { KEEP.set("language", ev.target.value); useLanguage(ev.target.value); });
	$("#s-pass").addEventListener("input", passMatch);
	$("#s-pass2").addEventListener("input", passMatch);
	$("#c-password").addEventListener("keydown", (ev) => { if (ev.key === "Enter") detect($('[data-do="detect"]')); });

	// the About panel: not a step of the rail; Back returns to the panel that was open
	function aboutOpen() {
		const open = () => {
			if (S.panel !== "about")
				S.back = S.panel;
			apply(() => R.about(S.about, h));
			show("about");
		};
		if (S.about)
			open();
		else if (!offline)
			call("GET", "/api/about").then(({ j }) => { S.about = j; open(); }).catch(() => {});
	}

	if (!offline)
		call("GET", "/api/about").then(({ j }) => { S.about = j; apply(() => R.hostNote(j)); }).catch(() => {});
	if (!offline)
		call("GET", "/api/defaults").then(({ j }) => {
			$("[data-version]").textContent = j.version || "—";
			S.home = j.home || "";
			if (!$("#i-backup").value)
				$("#i-backup").value = KEEP.get("backup_place") || j.backup_place;
			for (const b of $$("[data-browse]"))
				b.hidden = !j.browse;
			languages(j.languages || []);
		}).catch(() => {});
	show("connect");
	return { apply, show, stage, S, choicesShow, aboutOpen, poll, progress, redraw };
}
