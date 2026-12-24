"""Run the actual visibility expression against empty and populated columns."""
from pathlib import Path
import subprocess
import tempfile
src = Path(__file__).with_name('dock.inc').read_text()
expr = next(line.strip() for line in src.splitlines() if 'positionDividers(pinned' in line)
test = '''
#include <cassert>
#include <vector>
int main(){
    for(int pinned: {0,5}){
        for(int home: {0,15}){
            for(int count: {0,1,4,5,6,10,1,0}){
                std::vector<int> mid(home),run(count);
                double fade=count?1.:0.;
                auto positionDividers=[&](bool left,bool right){
                    assert(left==bool(pinned && (home || count)));
                    assert(right==bool(count && (home || pinned)));
                };
                EXPRESSION
            }
        }
    }
}
'''.replace('EXPRESSION',expr)
with tempfile.TemporaryDirectory() as root:
    binary = Path(root)/'divider_test'
    subprocess.run(['g++','-std=c++17','-x','c++','-','-o',binary], input=test,text=True,check=True)
    subprocess.run([binary],check=True)
print('PASS: divider visibility, including 0 -> 1 -> overflow -> 1 -> 0')
