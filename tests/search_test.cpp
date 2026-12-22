#include "../src/core.h"
#include <cstdio>
#include <cassert>
#include <chrono>
int main(){
  std::vector<Alias> al={{"ship",toU16("🚀"),findEmo(toU16("🚀"))},{"party",toU16("🎉🥳"),-1}};
  std::vector<int> u(EMO_N,0); std::vector<char> ok(EMO_N,1);
  for(auto q:{"ship","party","heart","thumbs up","+1","lol","fire","smile","happy","sad","cry","check","ok","100","red","cat","shrug",":tada:","us","flag mexico","pinata","coffee","love","think","skull","sparkles","arrow right","warning","zzzzq","HEA"}){
    auto r=search(q,al,u,ok); printf("%-12s %4zu ",q,r.size());
    for(size_t i=0;i<r.size()&&i<10;i++) printf("%s ",r[i]<0?toU8(al[-r[i]-1].text).c_str():toU8(EMO[r[i]].s).c_str()); puts("");}
  for(int i=0;i<EMO_N;i++){ assert(findEmo(EMO[i].s)==i); assert(toU16(toU8(EMO[i].s))==EMO[i].s); for(int t=1;t<6;t++) assert(findEmo(withTone(i,t))==i); }
  Grid g; g.secs={{"A",0,{1,2,3}},{"B",1,{4,5,6,7,8,9,10,11,12,13}}}; g.build(8,42,26);
  assert(g.cells.size()==13); assert(g.vertical(2,1)==5); assert(g.vertical(9,-1)==2); assert(g.vertical(10,1)==12); assert(g.vertical(0,-1)==0); assert(g.vertical(12,1)==12);
  auto t=std::chrono::steady_clock::now(); for(int i=0;i<100;i++) search("he",al,u,ok);
  printf("search us: %lld\n",(long long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-t).count()/100); puts("ok");
}
