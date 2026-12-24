"""Exercise the same easing and retarget formula as the native Dock."""
from pathlib import Path
import subprocess
import tempfile
src=Path(__file__).with_name("dock.inc").read_text()
sample=src[src.index("        double t=std::min(1.,double(GetTickCount64()"):src.index("        if(t>=1)stopTransition();")]
mix=next(line for line in src.splitlines() if "auto mix=" in line)
test="""
#include <cassert>
#include <algorithm>
int now=0;
int GetTickCount64(){return now;}
int main(){
    double progress=1;
    int began=0;
    MIX
    auto sample=[&](int elapsed,double a,double b){
        now=elapsed;
        SAMPLE
        return mix(a,b);
    };
    for(int i=0;i<6;i++){
        double start=1408.5-44*i;
        double target=std::max(1188.5,start-44);
        double previous=start;
        for(int ms=0;ms<=260;ms++){
            double current=sample(ms,start,target);
            assert(current<=previous && current>=target);
            assert(sample(0,current,start)==current);
            assert(sample(260,current,start)==start);
            previous=current;
        }
        assert(previous==target);
    }
}
""".replace('SAMPLE',sample).replace('MIX',mix)
with tempfile.TemporaryDirectory() as root:
    binary=Path(root)/'motion'
    subprocess.run(['g++','-std=c++17','-x','c++','-','-o',binary], input=test,text=True,check=True)
    subprocess.run([binary],check=True)
print('PASS: monotonic easing, slot cap, mid-transition reversal at every millisecond')
