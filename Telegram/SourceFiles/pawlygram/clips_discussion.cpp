// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_discussion.h"
#include <algorithm>
#include <QtCore/QRegularExpression>
#include <QtCore/QTextBoundaryFinder>

namespace Pawlygram::Clips::Discussion {
bool OwnNotice(const QString &text, quint64 self) {
	if (!self) return false;
	static const QRegularExpression lines(QStringLiteral("[\\r\\n\\v\\f\\x{85}\\x{2028}\\x{2029}]+"));
	const auto parts = text.split(lines, Qt::SkipEmptyParts);
	if (parts.empty()) return false;
	const auto &line = parts.front();
	const auto begin = line.indexOf(QChar('['));
	const auto end = line.indexOf(QChar(']'), begin+1);
	if (begin < 0 || end <= begin+1) return false;
	if (begin > 128) {
		// Swift measures the subject prefix in user-perceived characters, not UTF-16.
		QTextBoundaryFinder chars(QTextBoundaryFinder::Grapheme,line);
		int count=0;
		while(chars.position()<begin) {
			if(chars.toNextBoundary()<0 || ++count>128) return false;
		}
	}
	auto value = QStringView(line).sliced(begin+1, end-begin-1);
	while (!value.isEmpty() && (value.front() == QChar(' ') || value.front() == QChar('`'))) value = value.sliced(1);
	while (!value.isEmpty() && (value.back() == QChar(' ') || value.back() == QChar('`'))) value = value.first(value.size()-1);
	return value == QString::number(self);
}
bool InThread(int id, int root, int reply, int top, bool differentPeer) {
	return !differentPeer && id > root && root > 0 && reply > 0
		&& reply < id && (top > 0 ? top == root : reply == root);
}
bool Visible(const Comment &c, const Options &o) {
	if (c.id <= 0) return false;
	if (c.author == GroupHelp) return !c.forwarded && OwnNotice(c.text, o.self);
	return !o.ignored.contains(c.author)
		&& (o.voice || c.kind != Kind::Voice) && (o.stickers || c.kind != Kind::Sticker);
}
std::vector<Row> Rows(const QMap<int,Comment> &comments, const Options &o,
		const QSet<int> &expanded) {
	QMap<int,int> roots;
	QMap<int,std::vector<int>> children;
	std::vector<int> top;
	// Telegram IDs are strictly increasing in a single thread. Ignore a forward
	// pointer, self-loop or hidden/missing parent; orphaned replies remain visible.
	for (auto i = comments.begin(); i != comments.end(); ++i) {
		const auto &c=i.value();
		if (i.key()!=c.id || !Visible(c,o)) continue;
		const auto parent = roots.value(c.parent);
		if (parent && c.parent < c.id) {
			roots.insert(c.id,parent);
			children[parent].push_back(c.id);
		} else {
			roots.insert(c.id,c.id);
			top.push_back(c.id);
		}
	}
	std::sort(top.begin(),top.end(),[&](int a,int b) {
		if (o.popular) {
			const auto ah=comments.constFind(a)->hearts, bh=comments.constFind(b)->hearts;
			if (ah!=bh) return ah>bh;
		}
		return a>b;
	});
	std::vector<Row> result;
	for (const auto id:top) {
		result.push_back({id});
		const auto i=children.constFind(id);
		if (i==children.cend()) continue;
		const auto &v=*i;
		const auto end=expanded.contains(id)?v.size():std::size_t(1);
		for (auto j=std::size_t(0);j!=end;++j) result.push_back({v[j],1});
		if(v.size()>1) result.push_back({id,1,int(v.size()-1)});
	}
	return result;
}
Relation Relationship(bool enabled,bool eligible,bool existing,bool found,bool history) {
	if(!enabled || !eligible || !existing) return Relation::None;
	return found ? Relation::Friend : history ? Relation::Known : Relation::None;
}
} // namespace Pawlygram::Clips::Discussion
