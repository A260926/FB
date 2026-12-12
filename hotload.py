from pypinyin import lazy_pinyin, load_phrases_dict, load_single_dict, Style
before = lazy_pinyin('山', style=Style.TONE3)
try:
    load_single_dict({ord('山'): 'sa4n', ord('林'): None}, style='tone2')
except (TypeError, ValueError, AttributeError) as exc:
    print('patch rejected', type(exc).__name__)
print('single before and after:', before, lazy_pinyin('山', style=Style.TONE3))
load_phrases_dict({'雾港': [['wù']]})
print('phrase result:', lazy_pinyin('雾港', style=Style.TONE3))
