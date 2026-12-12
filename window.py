from drawille import Canvas
canvas = Canvas()
for y in range(4):
    for x in range(2):
        canvas.set(x,y)
print("dot-window rows:", ascii(canvas.rows(1, 1, 9, 11)))
