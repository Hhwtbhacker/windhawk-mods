# Model the 44 DIP slots on the current desktop.
for active in range(32):
    end = 1416.5
    start = 503.5+221+16
    right = end-44*min(active,5)
    assert (right-16-start)/44 == 15-min(5,active)
    assert max(0,44*active-(end-right)) == 44*max(0,active-5)
for n in range(20):
    home=list(range(20))
    running=[n]
    middle=[j for j in home if j not in running]
    assert n not in middle
    running.clear()
    assert [j for j in home if j not in running]==home
print('PASS: 0-31 running, five-slot cap and home order')
