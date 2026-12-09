use std::cmp::Ordering;

use crate::Lang;
use crate::alphabets;
use crate::core::{Info, InternalQuery, calculate_confidence};
use crate::trigrams;

/// Stack capacity for merged language scores. One script group contains at
/// most 37 languages on each side, so the union is well below 96.
const MAX_COMBINED_LANGS: usize = 96;
const MAX_SIDE_LANGS: usize = 64;

#[derive(Debug)]
#[allow(dead_code)] // Vec-based raw outcome used by the `dev` raw API
pub struct RawOutcome {
    pub scores: Vec<(Lang, f64)>,
    #[allow(dead_code)]
    pub alphabet_raw_outcome: alphabets::RawOutcome,
    pub trigram_raw_outcome: trigrams::RawOutcome,
}

pub fn detect(iquery: &InternalQuery) -> Option<Info> {
    let script = iquery.multi_lang_script.to_script();
    let text = iquery.text.as_str();
    let filter_list = iquery.filter_list;
    let multi_lang_script = iquery.multi_lang_script;

    // Alphabet scores in their sorted order.
    let mut alphabet_scores = [(Lang::Epo, 0.0f64); MAX_SIDE_LANGS];
    let (alphabet_count, a_n) =
        alphabets::detection::fill_scores_fast(iquery, &mut alphabet_scores);

    // Trigram scores in distance-sorted order.
    let profile_list = trigrams::detection::script_to_lang_profile_list(multi_lang_script);
    let mut trigram_scores = [(Lang::Epo, 0.0f64); MAX_SIDE_LANGS];
    let (trigram_count, t_n) = trigrams::detection::fill_scores_fast(
        text,
        filter_list,
        profile_list,
        &mut trigram_scores,
    );

    // Build `all_langs` in the exact order of the Vec-based raw merge:
    // alphabet ranking first, then trigram-only languages in trigram order.
    let mut all_langs = [Lang::Epo; MAX_COMBINED_LANGS];
    let mut all_n = 0usize;
    for i in 0..a_n {
        all_langs[all_n] = alphabet_scores[i].0;
        all_n += 1;
    }
    for i in 0..t_n {
        let lang = trigram_scores[i].0;
        if !all_langs[..all_n].contains(&lang) {
            all_langs[all_n] = lang;
            all_n += 1;
        }
    }

    if all_n == 0 {
        return None;
    }

    let alphabet_weight = calc_alphabet_weight(alphabet_count);
    let trigram_weight = 1.0 - alphabet_weight;

    let mut scores = [(Lang::Epo, 0.0f64); MAX_COMBINED_LANGS];
    for i in 0..all_n {
        let lang = all_langs[i];
        let a: f64 = alphabet_scores[..a_n]
            .iter()
            .find(|(l, _)| *l == lang)
            .map(|x| x.1)
            .unwrap_or(0.0);
        let t: f64 = trigram_scores[..t_n]
            .iter()
            .find(|(l, _)| *l == lang)
            .map(|x| x.1)
            .unwrap_or(0.0);

        debug_assert!(a >= 0.0);
        debug_assert!(a <= 1.0);
        debug_assert!(t >= 0.0);
        debug_assert!(t <= 1.0);

        let score = a * alphabet_weight + t * trigram_weight;

        debug_assert!(score >= 0.0);
        debug_assert!(score <= 1.0);

        scores[i] = (lang, score);
    }

    // Same descending-by-score unstable sort as `raw_detect`.
    scores[..all_n].sort_unstable_by(|a, b| {
        b.1.partial_cmp(&a.1).unwrap_or(Ordering::Less)
    });

    let opt_lang_score1 = Some(scores[0]);
    let opt_lang_score2 = if all_n > 1 { Some(scores[1]) } else { None };

    // TODO: Logic is duplicated in alphabets and trigrams. Consider refactoring
    opt_lang_score1.map(|(lang1, score1)| {
        let confidence = if let Some((_, score2)) = opt_lang_score2 {
            calculate_confidence(score1, score2, trigram_count)
        } else {
            1.0
        };
        Info::new(script, lang1, confidence)
    })
}

// TODO: optimize!
#[allow(dead_code)] // Vec-based raw pipeline used by the `dev` raw API
pub fn raw_detect(iquery: &InternalQuery) -> RawOutcome {
    let alphabet_raw_outcome: alphabets::RawOutcome = alphabets::raw_detect(iquery);
    let trigram_raw_outcome: trigrams::RawOutcome = trigrams::raw_detect(iquery);

    let alphabet_scores: &Vec<(Lang, f64)> = &alphabet_raw_outcome.scores;
    let trigram_scores: &Vec<(Lang, f64)> = &trigram_raw_outcome.scores;

    let mut all_langs: Vec<Lang> = alphabet_scores.iter().map(|x| x.0).collect();
    for (lang, _) in trigram_scores.iter() {
        if !all_langs.contains(lang) {
            all_langs.push(*lang);
        }
    }

    let count = alphabet_raw_outcome.count;

    let alphabet_weight = calc_alphabet_weight(count);
    let trigram_weight = 1.0 - alphabet_weight;

    let mut scores = Vec::with_capacity(all_langs.len());

    for lang in all_langs {
        let a: f64 = alphabet_scores
            .iter()
            .find(|(l, _)| l == &lang)
            .map(|x| x.1)
            .unwrap_or(0.0);
        let t: f64 = trigram_scores
            .iter()
            .find(|(l, _)| l == &lang)
            .map(|x| x.1)
            .unwrap_or(0.0);

        debug_assert!(a >= 0.0);
        debug_assert!(a <= 1.0);
        debug_assert!(t >= 0.0);
        debug_assert!(t <= 1.0);

        let score = a * alphabet_weight + t * trigram_weight;

        debug_assert!(score >= 0.0);
        debug_assert!(score <= 1.0);

        scores.push((lang, score));
    }

    scores.sort_unstable_by(|a, b| b.1.partial_cmp(&a.1).unwrap_or(std::cmp::Ordering::Less));

    RawOutcome {
        scores,
        alphabet_raw_outcome,
        trigram_raw_outcome,
    }
}

// Function that calculates weight of alphabet score depending on number of characters in the given
// text. The longer text the less significant alphabet weight is (and the more significant is
// trigram weight).
//
// y = -(x/300) + 2/3
// where:
//   x - number of characters
//   y = alphabet weight
//
//
//          alphabet weight
//          ^
//          |
//     2/3 -* (0; 2/3)
//          | \_
//          |   \_
//          |     \_
//          |       \_
//          |         \  (100; 1/3)
//     1/3 -|          *------------
//          |
//          +----------|------------> count
//         0          100
//
fn calc_alphabet_weight(count: usize) -> f64 {
    let weight = -(count as f64 / 300.0) + 2.0 / 3.0;
    weight.clamp(1.0 / 3.0, 2.0 / 3.0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_calc_alphabet_weight() {
        assert_eq!(calc_alphabet_weight(0), 2.0 / 3.0);
        assert_eq!(calc_alphabet_weight(50), 0.5);
        assert_eq!(calc_alphabet_weight(100), 1.0 / 3.0);
        assert_eq!(calc_alphabet_weight(200), 1.0 / 3.0);
    }
}
