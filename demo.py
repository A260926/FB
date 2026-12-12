from _perlin import noise2

def sample(x, y):
    return noise2(x, y, repeatx=29, repeaty=21)
a = sample(-0.375, -6.25)
b = sample(28.625, 14.75)
print(f"paired tile samples {a:.8f} and {b:.8f}")
