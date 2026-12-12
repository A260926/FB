from GTC import ureal

quantities = [ureal(2,.3,6), ureal(3,.4,9), ureal(4,.2)]
estimate = sum(quantities)
print(f"normal_u={estimate.u:.16g} normal_df={estimate.df:.16g}")
for scale in [1e-175, 1e175]:
    real = estimate * scale
    print(f"scale={scale:.1e} rescaled_u={real.u/scale:.16g} df={real.df:.16g}")
