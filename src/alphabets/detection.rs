use super::RawOutcome;
use super::{cyrillic, latin};
use crate::Lang;
use crate::core::{FilterList, Info, InternalQuery, LowercaseText, calculate_confidence};

const MAX_ALPHABET_OUT: usize = 64;

pub fn detect(iquery: &InternalQuery) -> Option<Info> {
    let mut scores = [(Lang::Epo, 0.0f64); MAX_ALPHABET_OUT];
    let (count, n) = fill_scores_fast(iquery, &mut scores);

    let opt_lang_score1 = if n > 0 { Some(scores[0]) } else { None };
    let opt_lang_score2 = if n > 1 { Some(scores[1]) } else { None };

    // TODO: Logic is duplicated in alphabets and trigrams. Consider refactoring
    opt_lang_score1.map(|(lang1, score1)| {
        let script = iquery.multi_lang_script.to_script();
        let confidence = if let Some((_, score2)) = opt_lang_score2 {
            calculate_confidence(score1, score2, count)
        } else {
            1.0
        };
        Info::new(script, lang1, confidence)
    })
}

/// Allocation-free alphabet scores in the exact order of [`raw_detect`]'s
/// `RawOutcome.scores`. Returns `(count, number_of_filled_scores)`.
pub(crate) fn fill_scores_fast(
    iquery: &InternalQuery,
    out: &mut [(Lang, f64)],
) -> (usize, usize) {
    use crate::scripts::grouping::MultiLangScript as MLS;

    let text = iquery.text.as_str();
    let filter_list: &FilterList = iquery.filter_list;
    match iquery.multi_lang_script {
        MLS::Cyrillic => cyrillic::fill_scores_fast(text, filter_list, out),
        MLS::Latin => latin::fill_scores_fast(text, filter_list, out),

        // TODO: implement alphabets for Arabic script
        MLS::Arabic => mock_scores(&[Lang::Ara, Lang::Urd, Lang::Pes], filter_list, out),

        // TODO: implement alphabets for Devanagari script
        MLS::Devanagari => mock_scores(&[Lang::Hin, Lang::Mar, Lang::Nep], filter_list, out),

        // TODO: implement alphabets for Hebrew script
        MLS::Hebrew => mock_scores(&[Lang::Heb, Lang::Yid], filter_list, out),
    }
}

/// Fast counterpart of [`build_mock`]: every allowed language gets score 1.0
/// in the hardcoded order. `count` stays 1 as in the original mock.
fn mock_scores(langs: &[Lang], filter_list: &FilterList, out: &mut [(Lang, f64)]) -> (usize, usize) {
    let mut n = 0usize;
    for &lang in langs {
        if filter_list.is_allowed(lang) {
            out[n] = (lang, 1.0);
            n += 1;
        }
    }
    (1, n)
}

#[allow(dead_code)] // Vec-based raw pipeline used by the `dev` raw API
pub fn raw_detect(iquery: &InternalQuery) -> RawOutcome {
    use crate::scripts::grouping::MultiLangScript as MLS;

    let lowercase = iquery.text.lowercase();
    let text: &LowercaseText = &lowercase;
    let filter_list: &FilterList = iquery.filter_list;
    match iquery.multi_lang_script {
        MLS::Cyrillic => cyrillic::alphabet_calculate_scores(text, filter_list),
        MLS::Latin => latin::alphabet_calculate_scores(text, filter_list),

        // TODO: implement alphabets for Arabic script
        MLS::Arabic => build_mock(vec![Lang::Ara, Lang::Urd, Lang::Pes], filter_list),

        // TODO: implement alphabets for Devanagari script
        MLS::Devanagari => build_mock(vec![Lang::Hin, Lang::Mar, Lang::Nep], filter_list),

        // TODO: implement alphabets for Hebrew script
        MLS::Hebrew => build_mock(vec![Lang::Heb, Lang::Yid], filter_list),
    }
}

#[allow(dead_code)]
fn build_mock(langs: Vec<Lang>, filter_list: &FilterList) -> RawOutcome {
    let filtered_langs = langs
        .into_iter()
        .filter(|lang| filter_list.is_allowed(*lang));
    let raw_scores = filtered_langs.clone().map(|l| (l, 1)).collect();
    let scores = filtered_langs.map(|l| (l, 1.0)).collect();
    RawOutcome {
        count: 1,
        raw_scores,
        scores,
    }
}
