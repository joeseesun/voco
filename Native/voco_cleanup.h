// [INPUT]: 读取识别文本或模型返回的候选稿。
// [OUTPUT]: 合并明确改口和相邻重复，整理口述列表。拒绝改义的精校稿。
// [POS]: 本地规则不读取窗口、录音和网络。选区改写走独立通道。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Foundation/Foundation.h>

static NSString *voco_replace(NSString *s, NSString *pattern, NSString *replacement) {
    return [s stringByReplacingOccurrencesOfString:pattern withString:replacement
        options:NSRegularExpressionSearch range:NSMakeRange(0,s.length)];
}

// 仅删除明确撤回的同类值。保留「周四不行，周五也不行」及条件句。
static NSString *voco_correct_values(NSString *text) {
    if ([text containsString:@"也不对"] || [text containsString:@"都不对"] ||
        [text containsString:@"如果"] || [text containsString:@"要是"]) return text;
    NSString *day = @"(?:周[一二三四五六日天]|星期[一二三四五六日天]|今天|明天|后天|(?:今天|明天)?[早晚]上|今[早晚]|明[早晚])";
    NSString *period = @"(?:凌晨|早上|上午|中午|下午|晚上)";
    NSString *clock = @"[零一二两三四五六七八九十0-9]{1,3}(?:点(?:半|[零一二三四五六七八九十0-9]{1,3}分)?|:[0-5][0-9])";
    NSString *hour = [NSString stringWithFormat:@"(?:%@)?%@",period,clock];
    NSString *pivot = @"[，,。 ]*+(?:哦|啊|呃|哎|嗯)?[，, ]*+(?:不对|说错了|我说错了|口误|更正一下|应该改成)[，,。 ]*+(?:是|改成|改到|应该是)?";
    if (![text containsString:@"不对"] && ![text containsString:@"错了"] &&
        ![text containsString:@"口误"] && ![text containsString:@"更正一下"] && ![text containsString:@"应该改成"]) return text;
    // 只改钟点时沿用原日期和时段。只改星期时沿用原钟点。
    NSString *repeatEnd = [NSString stringWithFormat:@"(%@)(的票|开会|见面|出发)%@(%@)\\2",day,pivot,day];
    text = voco_replace(text,repeatEnd,@"$3$2");
    NSString *changeHour = [NSString stringWithFormat:@"(%@)(开会|见面|出发)%@(%@)(?!开会|见面|出发)",clock,pivot,clock];
    text = voco_replace(text,changeHour,@"$3$2");
    NSString *keepPeriod = [NSString stringWithFormat:@"(%@)(%@)%@%@(%@)(%@)",day,period,clock,pivot,day,clock];
    text = voco_replace(text,keepPeriod,@"$3$2$4");
    NSString *keepHour = [NSString stringWithFormat:@"%@(%@)%@(%@)(?!%@)",day,hour,pivot,day,hour];
    text = voco_replace(text,keepHour,@"$2$1");
    NSString *dateTime = [NSString stringWithFormat:@"%@%@",day,hour];
    for (NSString *value in @[dateTime,day,clock,hour, @"[0-9零一二两三四五六七八九十百千万亿]{1,12} *(?:元|块钱|块|万元|美元|个人|份|个|件|次|台)",
                             @"[vV]?[0-9]{1,5}(?:\\.[0-9]{1,5}){1,3}"]) {
        NSString *pattern = [NSString stringWithFormat:@"(?<![0-9.])(?:%@)%@(%@)(?![0-9.])",value,pivot,value];
        for (int i=0;i<3;i++) {
            NSString *next = voco_replace(text,pattern,@"$1");
            if ([next isEqual:text]) break;
            text = next;
        }
    }
    // 同一动作的新宾语不跨越逗号。否定或并列句交给用户确认。
    if ([text containsString:@"不去"] || [text containsString:@"不要"] || [text containsString:@"别"] ||
        [text containsString:@"不是"] || [text containsString:@"不发"]) return text;
    NSString *action = @"(发给|交给|联系|通知|打开|改成|叫上|邀请|飞到|去|地点是)";
    NSString *name = @"(?:(?:(?!不要|不去|不发|改成|发给|还是|或者|别|和|或|再)[\\p{Han}]){2,4}|[A-Za-z]{2,20})";
    NSString *pattern = [NSString stringWithFormat:@"%@%@[，, ]+%@(?:\\1)?(%@)(?=[，,。！？ ]|$)",action,name,pivot,name];
    return voco_replace(text,pattern,@"$1$2");
}

static NSString *voco_organize(NSString *s) {
    if (s.length == 0 || s.length > 64000) return s;
    NSString *t = s;
    if ([s rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"“”「」『』\"‘’`"]].location == NSNotFound) {
        t = voco_correct_values(t);
        // 只去掉相邻的完整重复短句。保留「看看」「非常非常」及重复数字。
        t = voco_replace(t,@"(^|[，,。！？\\n])([\\p{Han}A-Za-z ]{3,48})(?:[，,。] *\\2)+(?=[，,。！？\\n]|$)",@"$1$2");
        t = voco_replace(t,@"(我想|我觉得|我们要|我们需要|麻烦你|请帮我)(?:[，, ]*\\1)+",@"$1");
        t = voco_replace(t,@"(^|[，,。！？ ])([\\p{Han}]{4,20})(?:\\2)+(?=[，,。！？ ]|$)",@"$1$2");
        t = voco_replace(t,@"(?i)\\b(I think|I want to|we need to|please|let us)(?:[, ]+\\1)+\\b",@"$1");
        if ([t containsString:@"第一"] && [t containsString:@"第二"]) {
            NSString *list = voco_replace(t,@"(^|[，,。：:；; ])第([一二三四五六七八九十])点(?=[^，,、：: 。])",@"$1第$2，");
            NSString *ordered = @"(?:^|[，,。：:；; ])第一(?:点|项)?[，,、：: ]+[^\\n]{1,512}?[，,。；; ]第二(?:点|项)?[，,、：: ]+";
            if ([list rangeOfString:ordered options:NSRegularExpressionSearch].location != NSNotFound) {
                t = list;
                NSArray *ordinals = @[@"一",@"二",@"三",@"四",@"五",@"六",@"七",@"八",@"九",@"十"];
                NSUInteger start = 0;
                for (NSUInteger i=0;i<ordinals.count;i++) {
                    NSString *p = [NSString stringWithFormat:@"(^|[，,。：:；; ])第%@(?:点|项)?[，,、：: ]+",ordinals[i]];
                    NSRange r = [t rangeOfString:p options:NSRegularExpressionSearch range:NSMakeRange(start,t.length-start)];
                    if (r.location == NSNotFound) break;
                    NSString *label = [NSString stringWithFormat:@"%@%lu. ",r.location ? (i ? @"\n" : @"：\n") : @"",i+1];
                    t = [t stringByReplacingCharactersInRange:r withString:label];
                    start = r.location + label.length;
                }
            }
        }
    }
    return t.length ? t : s;
}

// 自动精校只允许断句和排版。词序、数值、否定、路径和代码符号必须原样保留。
static BOOL voco_safe_proofread(NSString *local, NSString *candidate) {
    if (!candidate.length || candidate.length > local.length * 2 + 8) return NO;
    if ([local containsString:@"`"] || [local containsString:@"://"] || [local containsString:@"--"]) return NO;
    NSString *skip = @"[，。！？、；：]|(?<![a-zA-Z0-9])[,!?;]|(?<![a-zA-Z0-9])\\s+(?![a-zA-Z0-9])";
    return [voco_replace(local,skip,@"") isEqual:voco_replace(candidate,skip,@"")];
}
