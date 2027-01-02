#include "pawlygram/clips_cover_policy.h"
#include <cstdio>
#include <vector>
namespace Policy=Pawlygram::Clips::CoverPolicy;
int main() {
	int checks=0,fail=0; const auto test=[&](bool v){++checks;fail+=!v;};
	for(unsigned b=0;b<32;++b) test(Policy::Candidate(b&1,b&2,b&4,b&8,b&16)==(b==1));
	for(unsigned b=0;b<128;++b) test(Policy::Network(b&1,b&2,b&4,b&8,b&16,b&32,b&64)==((b&7)==7&&(b&24)!=0&&(!(b&32)||(b&64))));
	for(unsigned b=0;b<1024;++b){
		int position=0;std::vector<int> actual,expected;
		Policy::LookBehind([&]{return ++position<=10;},[&]{if(b&(1U<<(position-1))) {actual.push_back(position);return true;}return false;});
		for(int i=0;i<6&&expected.size()<2;++i)if(b&(1U<<i))expected.push_back(i+1);
		test(actual==expected);
	}
	struct Row{int id;bool visible;};
	std::vector<Row> q;for(int i=0;i<100;++i)q.push_back({i,i>=60});
	for(int i=60;i<100;++i) {const auto it=Policy::Next(q);test(it!=q.end()&&it->id==i);q.erase(it);}
	for(int i=0;i<60;++i) {const auto it=Policy::Next(q);test(it!=q.end()&&it->id==i);q.erase(it);}
	test(Policy::Next(q)==q.end());test(Policy::Concurrent==3);test(Policy::FallbackMs>0);
	std::printf("%d/%d chat-cover policy checks passed\n",checks-fail,checks);
	return fail!=0;
}
