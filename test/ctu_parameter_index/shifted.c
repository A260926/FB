/* A relay that subtracts a constant while forwarding the index. The two
 * constants combine to an out of bounds access.
 */
void leaf_shifted(int *p, int i)
{
    p[i - 3] = 1;
}

void relay_shifted(int n, int *p)
{
    leaf_shifted(p, n - 2);
}

void shifted_entry(void)
{
    int a[4] = {0};
    relay_shifted(3, a);
}
