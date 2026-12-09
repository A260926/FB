use hashbrown::HashMap;

use super::utils::{
    StackPosTable, STACK_POS_CAP, TextPositions, TrigramsWithPositions, build_text_positions,
    get_trigrams_with_positions, pack_trigram,
};
use super::{ARABIC_LANGS, CYRILLIC_LANGS, DEVANAGARI_LANGS, HEBREW_LANGS, LATIN_LANGS};
use super::{LangProfile, LangProfileList};
use super::{MAX_TOTAL_DISTANCE, MAX_TRIGRAM_DISTANCE, Trigram};
use crate::Lang;
use crate::core::{FilterList, Info, InternalQuery, Text, calculate_confidence};
use crate::scripts::grouping::MultiLangScript;

/// Every profile list has at most 37 languages (Latin); 64 is a safe stack
/// capacity for the per-script score arrays.
const MAX_SCRIPT_LANGS: usize = 64;

#[derive(Debug)]
#[allow(dead_code)] // Vec-based raw outcome used by the `dev` raw API
pub struct RawOutcome {
    pub trigrams_count: usize,
    #[allow(dead_code)]
    pub raw_distances: Vec<(Lang, u32)>,
    pub scores: Vec<(Lang, f64)>,
}

#[inline]
pub fn detect(iquery: &InternalQuery) -> Option<Info> {
    let lang_profile_list = script_to_lang_profile_list(iquery.multi_lang_script);
    let mut scores = [(Lang::Epo, 0.0f64); MAX_SCRIPT_LANGS];
    let (trigrams_count, n) = fill_scores_fast(
        iquery.text.as_str(),
        iquery.filter_list,
        lang_profile_list,
        &mut scores,
    );

    // The buffer is filled in sorted order; locate the two leading entries.
    let opt_lang_score1 = if n > 0 { Some(scores[0]) } else { None };
    let opt_lang_score2 = if n > 1 { Some(scores[1]) } else { None };

    // TODO: Logic is duplicated in alphabets. Consider refactoring
    opt_lang_score1.map(|(lang1, score1)| {
        let script = iquery.multi_lang_script.to_script();
        let confidence = if let Some((_, score2)) = opt_lang_score2 {
            calculate_confidence(score1, score2, trigrams_count)
        } else {
            1.0
        };
        Info::new(script, lang1, confidence)
    })
}

/// Fills `out` with `(Lang, raw_score)` pairs in the same order as
/// [`raw_detect`]'s `scores` (languages sorted by ascending distance), and
/// returns `(unique_text_trigrams, number_of_filled_scores)`; the trigram
/// count is used for confidence calculation.
#[inline]
pub(crate) fn fill_scores_fast(
    text: &str,
    filter_list: &FilterList,
    lang_profile_list: LangProfileList,
    out: &mut [(Lang, f64)],
) -> (usize, usize) {
    let positions = build_text_positions(text);
    let unique_trigrams_count = positions.len();

    let mut lang_distances = [(Lang::Epo, 0u32); MAX_SCRIPT_LANGS];
    let mut n = 0usize;

    // Match the concrete index once so the 300-trigram profile loop stays
    // monomorphic and the packed key is hashed directly.
    match &positions {
        TextPositions::Stack(table) => {
            for &(lang, lang_trigrams) in lang_profile_list {
                if !filter_list.is_allowed(lang) {
                    continue;
                }
                let dist = distance_with_stack_table(lang_trigrams, table);
                lang_distances[n] = (lang, dist);
                n += 1;
            }
        }
        TextPositions::Heap(map) => {
            for &(lang, lang_trigrams) in lang_profile_list {
                if !filter_list.is_allowed(lang) {
                    continue;
                }
                let dist = calculate_distance(lang_trigrams, map);
                lang_distances[n] = (lang, dist);
                n += 1;
            }
        }
    }

    // Sort languages by distance, exactly like the Vec-based path.
    lang_distances[..n].sort_unstable_by_key(|(_, dist)| *dist);

    let max_dist = unique_trigrams_count as u32 * MAX_TRIGRAM_DISTANCE;
    for i in 0..n {
        out[i] = (
            lang_distances[i].0,
            distance_to_raw_score(lang_distances[i].1, max_dist),
        );
    }

    (unique_trigrams_count, n)
}

#[inline]
fn distance_with_stack_table(
    lang_trigrams: LangProfile,
    text_trigrams: &StackPosTable<STACK_POS_CAP>,
) -> u32 {
    let mut total_dist = 0u32;

    for (i, &trigram) in lang_trigrams.iter().enumerate() {
        let dist = match text_trigrams.get(pack_trigram(trigram)) {
            Some(n) => (n as i32 - i as i32).unsigned_abs(),
            None => MAX_TRIGRAM_DISTANCE,
        };
        total_dist += dist;
    }

    let count = text_trigrams.len() as u32;

    if MAX_TRIGRAM_DISTANCE > count {
        let delta = MAX_TRIGRAM_DISTANCE - count;
        total_dist -= delta * MAX_TRIGRAM_DISTANCE;
    }

    total_dist.clamp(0, MAX_TOTAL_DISTANCE)
}

#[inline]
#[allow(dead_code)] // Vec-based raw pipeline used by the `dev` raw API
pub fn raw_detect(iquery: &InternalQuery) -> RawOutcome {
    let lang_profile_list = script_to_lang_profile_list(iquery.multi_lang_script);
    calculate_scores_in_profiles(&iquery.text, iquery.filter_list, lang_profile_list)
}

pub(crate) fn script_to_lang_profile_list(script: MultiLangScript) -> LangProfileList {
    use MultiLangScript as MLS;
    match script {
        MLS::Latin => LATIN_LANGS,
        MLS::Cyrillic => CYRILLIC_LANGS,
        MLS::Arabic => ARABIC_LANGS,
        MLS::Devanagari => DEVANAGARI_LANGS,
        MLS::Hebrew => HEBREW_LANGS,
    }
}

#[inline]
#[allow(dead_code)] // used by the retained Vec-based raw pipeline
fn calculate_scores_in_profiles(
    text: &Text,
    filter_list: &FilterList,
    lang_profile_list: LangProfileList,
) -> RawOutcome {
    let mut lang_distances: Vec<(Lang, u32)> = vec![];

    let TrigramsWithPositions {
        trigram_positions, ..
    } = get_trigrams_with_positions(&text.lowercase());
    let unique_trigrams_count = trigram_positions.len();

    for &(lang, lang_trigrams) in lang_profile_list {
        if !filter_list.is_allowed(lang) {
            continue;
        }
        let dist = calculate_distance(lang_trigrams, &trigram_positions);
        lang_distances.push(((lang), dist));
    }

    // Sort languages by distance
    lang_distances.sort_unstable_by_key(|(_, dist)| *dist);

    let max_dist = unique_trigrams_count as u32 * MAX_TRIGRAM_DISTANCE;

    let raw_scores = lang_distances
        .iter()
        .map(|&(lang, distance)| (lang, distance_to_raw_score(distance, max_dist)))
        .collect();

    RawOutcome {
        trigrams_count: unique_trigrams_count,
        scores: raw_scores,
        raw_distances: lang_distances,
    }
}

#[inline]
fn calculate_distance(lang_trigrams: LangProfile, text_trigrams: &HashMap<Trigram, u32>) -> u32 {
    let mut total_dist = 0u32;

    for (i, &trigram) in lang_trigrams.iter().enumerate() {
        let dist = match text_trigrams.get(&trigram) {
            Some(&n) => (n as i32 - i as i32).unsigned_abs(),
            None => MAX_TRIGRAM_DISTANCE,
        };
        total_dist += dist;
    }

    let count = text_trigrams.len() as u32;

    if MAX_TRIGRAM_DISTANCE > count {
        let delta = MAX_TRIGRAM_DISTANCE - count;
        total_dist -= delta * MAX_TRIGRAM_DISTANCE;
    }

    total_dist.clamp(0, MAX_TOTAL_DISTANCE)
}

#[inline]
fn distance_to_raw_score(distance: u32, max_distance: u32) -> f64 {
    let similarity = max_distance - distance;
    similarity as f64 / max_distance as f64
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_when_german_is_given() {
        let text = "Die Ordnung muss für immer in diesem Codebase bleiben";
        let iq = InternalQuery {
            text: Text::new(text),
            filter_list: &FilterList::default(),
            multi_lang_script: MultiLangScript::Latin,
        };
        let raw_outcome = raw_detect(&iq);

        assert_eq!(raw_outcome.trigrams_count, 50);

        let &(first_lang, first_score) = raw_outcome.scores.first().unwrap();
        let &(_last_lang, last_score) = raw_outcome.scores.last().unwrap();

        assert_eq!(first_lang, Lang::Deu);

        assert!(first_score >= 0.0);
        assert!(first_score <= 1.0);

        assert!(last_score >= 0.0);
        assert!(last_score <= 1.0);
    }
}
