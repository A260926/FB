// Scores one utterance against a transcript that differs from what the
// acoustic model emits in a single position, while the model's output
// logits are made progressively sharper (as happens late in training or
// with a low softmax temperature).  Prints the CTC loss for each sharpness.
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include <ctc.h>

int main() {
    const int alphabet_size = 30, T = 120, L = 40, blank = 0;
    std::mt19937 gen(2024);
    std::normal_distribution<float> noise(0.f, 1.f);
    std::uniform_int_distribution<int> sym(1, alphabet_size - 1);

    std::vector<int> labels(L);
    for (auto& l : labels) l = sym(gen);

    // emitted alignment: label k sits on frame 3k+1, blanks elsewhere
    std::vector<float> base(alphabet_size * T);
    for (int t = 0; t < T; ++t) {
        int target = (t % 3 == 1 && t / 3 < L) ? labels[t / 3] : blank;
        for (int r = 0; r < alphabet_size; ++r)
            base[t * alphabet_size + r] = noise(gen) + (r == target ? 6.f : 0.f);
    }
    // the reference transcript disagrees with the model at one position
    std::vector<int> transcript = labels;
    transcript[L / 2] = transcript[L / 2] % (alphabet_size - 1) + 1;

    ctcOptions options{};
    options.loc = CTC_CPU;
    options.num_threads = 1;
    options.blank_label = blank;
    std::vector<int> label_lengths = {L}, input_lengths = {T};
    size_t bytes = 0;
    get_workspace_size(label_lengths.data(), input_lengths.data(), alphabet_size, 1,
                       options, &bytes);
    std::vector<char> workspace(bytes);

    std::printf("%10s %14s %14s\n", "sharpness", "loss", "loss/sharpness");
    for (float k = 1.f; k <= 256.f; k *= 2.f) {
        std::vector<float> acts(base.size()), grads(base.size());
        for (size_t i = 0; i < base.size(); ++i) acts[i] = base[i] * k;
        float cost = 0.f;
        compute_ctc_loss(acts.data(), grads.data(), transcript.data(),
                         label_lengths.data(), input_lengths.data(), alphabet_size, 1,
                         &cost, workspace.data(), options);
        std::printf("%10.0f %14.4f %14.4f\n", k, cost, cost / k);
    }
    return 0;
}
