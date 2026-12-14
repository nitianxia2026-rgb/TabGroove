#include "core/Track.h"

#include <algorithm>

namespace tabgroove {

std::vector<int> defaultTuningForKind(InstrumentKind kind) {
    switch (kind) {
        case InstrumentKind::AcousticGuitar:
        case InstrumentKind::ElectricGuitar:
            // stringIdx 0..5 -> 1弦 e4 (64) 到 6弦 E2 (40)
            return {64, 59, 55, 50, 45, 40};
        case InstrumentKind::ElectricBass:
            // stringIdx 0..3 -> 1弦 G2 (43) 到 4弦 E1 (28)
            return {43, 38, 33, 28};
        case InstrumentKind::DrumKit:
            return {};
    }
    return {};
}

int stringCountForKind(InstrumentKind kind) {
    if (kind == InstrumentKind::AcousticGuitar || kind == InstrumentKind::ElectricGuitar) {
        return 6;
    }
    if (kind == InstrumentKind::ElectricBass) {
        return 4;
    }
    return 0;//鼓，弦个数为0
}

//---Track类成员定义---
Track::Track(InstrumentKind kind, std::string name)
    : name_(std::move(name)),//这里参数列表符合调用直觉，初始化列表和成员实际声明的顺序一致private中；
      kind_(kind),
      overdriveEnabled_(kind == InstrumentKind::ElectricGuitar) {}
      //仅电吉他在创建时，默认打开失真；其他乐器默认为false

void Track::setVolume(float volume0To1) {
    volume_ = std::clamp(volume0To1, 0.0f, 1.0f);
    //clamp在c++17中，夹子控制数值在0-1，防止读入坏数据爆音。
}

bool Track::isEffectEnabled(EffectKind effect) const {
    switch (effect) {
        case EffectKind::Overdrive: return overdriveEnabled_;
        case EffectKind::Delay:     return delayEnabled_;
        case EffectKind::LowPass:   return lowPassEnabled_;
    }
    return false;//根据选择的switch枚举效果类型，（只读）读取对象中对应效果开启标志成员
}

void Track::setEffectEnabled(EffectKind effect, bool enabled) {
    switch (effect) {
        case EffectKind::Overdrive: overdriveEnabled_ = enabled; break;
        case EffectKind::Delay:     delayEnabled_ = enabled; break;
        case EffectKind::LowPass:   lowPassEnabled_ = enabled; break;
    }
}//设置对应的效果的bool

void Track::fillCommonSnapshot(TrackSnapshot& snap) const {
    snap.name = name_;
    snap.kind = kind_;
    snap.volume = volume_;
    snap.muted = muted_;
    snap.soloed = soloed_;
    snap.overdriveEnabled = overdriveEnabled_;
    snap.delayEnabled = delayEnabled_;
    snap.lowPassEnabled = lowPassEnabled_;
}//只读，向传入的snap快递箱中填入track中的基本元素，这样派生类就只需要添入自己的派生成员

//Stringtrack类成员定义

StringTrack::StringTrack(InstrumentKind kind, std::string name, int measureCount, int slotsPerBar)
    : Track(kind, std::move(name)),//先构造基类track
      stringCount_(stringCountForKind(kind)),
      tuningMidi_(defaultTuningForKind(kind)) {//也体现顺序，因为默认音高和弦个数是需要先填入成员kind才能确定的
    const /*这里const by default*/ int safeMeasures = std::max(1, measureCount);//设置至少为1，防止传入0或者负数
    const int safeSlots = std::max(1, slotsPerBar);
    measures_.assign(static_cast<size_t>(safeMeasures), makeEmptyMeasure(stringCount_, safeSlots));
}
//////////////////
//小节初始化、增添、删除
StringMeasureData StringTrack::makeEmptyMeasure(int stringCount, int slotsPerBar) {
    //返回一小节的弦乐器轨
    StringMeasureData m;
    m.notes.assign(static_cast<size_t>(stringCount),
                   std::vector<StringNoteData>(static_cast<size_t>(slotsPerBar)));
    return m;
}

void StringTrack::addMeasure(int slotsPerBar) {
    measures_.push_back(makeEmptyMeasure(stringCount_, std::max(1, slotsPerBar)));
}

void StringTrack::removeLastMeasure() {
    if (measures_.size() > 1) {
        measures_.pop_back();
    }
}
/////////////////////
//用于改变轨道拍号，进行小节末的补充或者切除处理
void StringTrack::resizeSlotsPerBar(int newSlotsPerBar) {
    const int safeSlots = std::max(1, newSlotsPerBar);//先设置safeslots
    for (auto& measure : measures_) {//遍历小节
        for (auto& row : measure.notes) {//遍历弦
            row.resize(static_cast<size_t>(safeSlots));
            //拍号缩小时（如 4/4 -> 3/4），裁剪任何延伸越过新小节边界的音符时值
            for (int s = 0; s < safeSlots; ++s) {//遍历16/12个slot
                auto& note = row[static_cast<size_t>(s)];
                //对每一弦开头设引用变量note
                if (note.fret >= 0) {
                    note.durationSteps = std::min(note.durationSteps, safeSlots - s);
                    //截断每一小节最后一个音符，至适配新末尾分界线
                }
            }
        }
    }
}
/*
measures_                 : vector<StringMeasureData>      // [第几小节]  (比如 0..3 共4小节)
  └─ [m].notes            : vector<vector<StringNoteData>> // 这一小节的整张 6x16 乐谱表
       └─ [s]             : vector<StringNoteData>         // [第几根弦]  (0=最顶1弦 .. 5=最底6弦)
            └─ [t]        : StringNoteData                 // [第几格时间] (0..15 或 0..11)
                 ├─ fret          (-1 空格，0..24 品位)
                 ├─ durationSteps (占几格：1/2/4/8/16)
                 └─ articulation  (Normal/PalmMute/LetRing/Slide)
*/

TrackSnapshot StringTrack::buildSnapshot() const {
    TrackSnapshot snap;
    fillCommonSnapshot(snap);//使用工具填充轨道基本信息
    snap.stringCount = stringCount_;//三个派生成员填入
    snap.tuningMidi = tuningMidi_;
    snap.stringMeasures = measures_;
    return snap;
}

/////////////////////////

std::unique_ptr<Track> StringTrack::clone() const {
    return std::make_unique<StringTrack>(*this);
    //在堆上克隆出一个新的轨道对象，并交出指向这个克隆体的unique指针
}

////////////////////////
//核心setnote

bool StringTrack::setNote(int measureIdx, int slotIdx, int stringIdx,
                          int fret, int durationSteps, Articulation tech)
                           {
    /////////////////////////越界判断
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return false;
    //访问的小节越界了
    if (stringIdx < 0 || stringIdx >= stringCount_) return false;
    //访问的弦越界了
    if (fret < 0 || fret > 24) return false;
    //访问的品位越界了
    auto& row = measures_[static_cast<size_t>(measureIdx)].notes[static_cast<size_t>(stringIdx)];
    const int slotsPerBar = static_cast<int>(row.size());
    //根据当前小节+弦，确定该小节的slot数
    if (slotIdx < 0 || slotIdx >= slotsPerBar) return false;
    //访问的slot越界了
    const int clampedDur = std::clamp(durationSteps, 1, slotsPerBar - slotIdx);
    //取最长的剩余空间，取新音符的，时值，与，末尾间距，的最大值

    /////////////////////////逻辑任务

    //1.截断前面延伸越过 slotIdx 的同弦旧音符
    for (int p = 0; p < slotIdx; ++p) {
        //取idx之前的p，由p->idx进行逐个检查
        auto& prev = row[static_cast<size_t>(p)];
        //取引用，为了能够修改数据
        if (prev.fret >= 0 && p + prev.durationSteps > slotIdx) {
            //如果判断该位置有音符且该位置的旧音符，与即将放置在idx的新音符冲突
            prev.durationSteps = slotIdx - p;
            //则该位置的旧音符的时值，缩短至，新音符的开始。同弦截断
        }
    }
    // 2.清除被当前新音符时值区间覆盖的后续同弦旧音符
    for (int s = slotIdx + 1; s < slotIdx + clampedDur && s < slotsPerBar; ++s) {
        row[static_cast<size_t>(s)] = StringNoteData{};
        //若覆盖，则把被覆盖的旧音符变成默认初始的元音符结构体对象，这里使用默认构造的写法{}
    }

    StringNoteData note;
    note.fret = fret;
    note.durationSteps = clampedDur;
    note.articulation = tech;
    row[static_cast<size_t>(slotIdx)] = note;
    //row为一开始申请的引用，将内容打包到note存入对象中
    return true;
}

///////////////////
//clearnote删除音符
bool StringTrack::clearNote(int measureIdx, int slotIdx, int stringIdx) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return false;
    if (stringIdx < 0 || stringIdx >= stringCount_) return false;

    auto& row = measures_[static_cast<size_t>(measureIdx)].notes[static_cast<size_t>(stringIdx)];
    if (slotIdx < 0 || slotIdx >= static_cast<int>(row.size())) return false;
    //检查边界
    auto& cell = row[static_cast<size_t>(slotIdx)];
    if (cell.fret < 0) return false;
    //检查这个格子里面是否有音符，避免用户对着空格子狂按delete，这样会塞满撤销栈
    cell = StringNoteData{};
    return true;
}
//////////////
//只读，查询函数noteAt
StringNoteData StringTrack::noteAt(int measureIdx, int slotIdx, int stringIdx) const {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return StringNoteData{};
    if (stringIdx < 0 || stringIdx >= stringCount_) return StringNoteData{};
    const auto& row = measures_[static_cast<size_t>(measureIdx)].notes[static_cast<size_t>(stringIdx)];
    if (slotIdx < 0 || slotIdx >= static_cast<int>(row.size())) return StringNoteData{};
    return row[static_cast<size_t>(slotIdx)];
    //按值返回数据：1.若越界则返回临时对象，对象销毁，若返回引用，引用悬空 2.返回的对象很小，内存开销不大

}

std::vector<StringNoteData> StringTrack::stringRow(int measureIdx, int stringIdx) const {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return {};
    if (stringIdx < 0 || stringIdx >= stringCount_) return {};
    return measures_[static_cast<size_t>(measureIdx)].notes[static_cast<size_t>(stringIdx)];
}

void StringTrack::restoreStringRow(int measureIdx, int stringIdx, const std::vector<StringNoteData>& row) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return;
    if (stringIdx < 0 || stringIdx >= stringCount_) return;
    measures_[static_cast<size_t>(measureIdx)].notes[static_cast<size_t>(stringIdx)] = row;
}

////////////////////////////////////////////////////////

//drumtrack类成员定义

DrumTrack::DrumTrack(std::string name, int measureCount, int slotsPerBar)
    : Track(InstrumentKind::DrumKit, std::move(name)) {//鼓轨类型固定为DrumKit，构造时直接传给基类Track
    const int safeMeasures = std::max(1, measureCount);//设置至少为1，防止传入0或者负数
    const int safeSlots = std::max(1, slotsPerBar);
    measures_.assign(static_cast<size_t>(safeMeasures), makeEmptyMeasure(safeSlots));
}
//////////////////
//小节初始化、增添、删除
DrumMeasureData DrumTrack::makeEmptyMeasure(int slotsPerBar) {
    //返回一小节的鼓轨（slotsPerBar个空口袋）
    DrumMeasureData m;
    m.slotHits.assign(static_cast<size_t>(slotsPerBar), {});//每个时间槽初始化为空的vector<DrumHitData>
    return m;
}

void DrumTrack::addMeasure(int slotsPerBar) {
    measures_.push_back(makeEmptyMeasure(std::max(1, slotsPerBar)));
}

void DrumTrack::removeLastMeasure() {
    if (measures_.size() > 1) {
        measures_.pop_back();
    }
}
/////////////////////
//用于改变轨道拍号，进行小节末的补充或者切除处理
void DrumTrack::resizeSlotsPerBar(int newSlotsPerBar) {
    const int safeSlots = std::max(1, newSlotsPerBar);//先设置safeslots
    for (auto& measure : measures_) {//遍历小节
        measure.slotHits.resize(static_cast<size_t>(safeSlots));
        //鼓点是瞬时触发没有持续时值，直接resize补空口袋或裁掉末尾槽即可，不需要像弦轨那样截断durationSteps
    }
}

TrackSnapshot DrumTrack::buildSnapshot() const {
    TrackSnapshot snap;
    fillCommonSnapshot(snap);//使用工具填充轨道基本信息
    snap.stringCount = 0;//鼓轨没有弦数与定弦，按契约明确置空
    snap.tuningMidi.clear();
    snap.drumMeasures = measures_;//填入鼓轨派生成员
    return snap;
}

/////////////////////////

std::unique_ptr<Track> DrumTrack::clone() const {
    return std::make_unique<DrumTrack>(*this);
    //在堆上克隆出一个新的鼓轨对象，并交出指向这个克隆体的unique指针
}


/*
measures_                 : vector<DrumMeasureData>        // [第几小节]
  └─ [m].slotHits         : vector<vector<DrumHitData>>    // 这一小节的 16 个时间槽
       └─ [t]             : vector<DrumHitData>            // [第几格时间] 的口袋（里面装 0~N 个同时敲的鼓件）
            └─ [k]        : DrumHitData                    // 单个鼓件打击
                 ├─ piece    (Kick/Snare/ClosedHiHat/...)
                 └─ velocity (Ghost/Normal/Accent)
*/
////////////////////////
//核心setHit
bool DrumTrack::setHit(int measureIdx, int slotIdx, DrumPiece piece, VelocityLevel vel) {
    /////////////////////////越界判断
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return false;
    //访问的小节越界了
    auto& slotHits = measures_[static_cast<size_t>(measureIdx)].slotHits;
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slotHits.size())) return false;
    //访问的slot越界了

    //逻辑任务
    auto& hits = slotHits[static_cast<size_t>(slotIdx)];//取当前时间槽口袋的引用，以便原地增删鼓件
    //同槽闭镲与开镲互斥，同鼓件覆盖更新力度的，删除，逻辑（erase-remove_if惯用法：remove_if只把待删元素移到末尾，erase负责真正截断删除）
    hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const DrumHitData& h) {//lambda函数捕获外界变量piece
        /*
        1. 原来 hits:        [ 闭镲, 底鼓, 军鼓 ]        (size = 3)
        2. remove_if 搬家后: [ 底鼓, 军鼓 | 垃圾 ]        (size 还是 3！返回 "|" 的位置)
        3. hits.erase 裁尾:  [ 底鼓, 军鼓 ]              (真正变成 size = 2)
        4. hits.push_back:   [ 底鼓, 军鼓, 开镲 ]        (size = 3，闭镲被换成了开镲！)
        */
        //remove_if将判断bool为true的送到末尾，并返回对应的迭代器，然后由erase从这个返回值，一直删除到最后
        if (h.piece == piece) return true;//同一个鼓件先删旧的，下面再重新压入新力度
        if (piece == DrumPiece::ClosedHiHat && h.piece == DrumPiece::OpenHiHat) return true;//写入闭镲时删掉同槽开镲
        if (piece == DrumPiece::OpenHiHat && h.piece == DrumPiece::ClosedHiHat) return true;//写入开镲时删掉同槽闭镲
        return false;
    }), hits.end());
    hits.push_back(DrumHitData{piece, vel});//把本次敲击放入当前槽口袋
    return true;
}

///////////////////
//clearHit删除单个鼓件
bool DrumTrack::clearHit(int measureIdx, int slotIdx, DrumPiece piece) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return false;
    auto& slotHits = measures_[static_cast<size_t>(measureIdx)].slotHits;
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slotHits.size())) return false;
    //////////////检查边界
    auto& hits = slotHits[static_cast<size_t>(slotIdx)];
    const auto oldSize = hits.size();//记录删除前口袋大小
    hits.erase(std::remove_if(hits.begin(), hits.end(),
                              [&](const DrumHitData& h) { return h.piece == piece; }),
               hits.end());
    return hits.size() != oldSize;
    //只有确实删掉了鼓件（这里因为仅涉及删除操作，故可以用器件个数来判断是否删除）才返回true，避免对着没有该鼓件的空格狂按delete塞满撤销栈
}

///////////////////
//clearMeasure清空整小节鼓点
bool DrumTrack::clearMeasure(int measureIdx, int slotsPerBar) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return false;
    measures_[static_cast<size_t>(measureIdx)] = makeEmptyMeasure(std::max(1, slotsPerBar));
    //直接用一整节空口袋覆盖当前小节
    return true;
}

//////////////
//只读，查询函数hitsAt
std::vector<DrumHitData> DrumTrack::hitsAt(int measureIdx, int slotIdx) const {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return {};
    const auto& slotHits = measures_[static_cast<size_t>(measureIdx)].slotHits;
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slotHits.size())) return {};
    return slotHits[static_cast<size_t>(slotIdx)];
    //按值返回该槽口袋的副本：1.越界时返回空vector不会产生悬空引用 2.单槽最多只有8个鼓件，拷贝开销极小
}

void DrumTrack::restoreSlotHits(int measureIdx, int slotIdx, const std::vector<DrumHitData>& hits) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return;
    auto& slotHits = measures_[static_cast<size_t>(measureIdx)].slotHits;
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slotHits.size())) return;
    slotHits[static_cast<size_t>(slotIdx)] = hits;
}

DrumMeasureData DrumTrack::measureAt(int measureIdx) const {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return {};
    return measures_[static_cast<size_t>(measureIdx)];
}

void DrumTrack::restoreMeasure(int measureIdx, const DrumMeasureData& measure) {
    if (measureIdx < 0 || measureIdx >= static_cast<int>(measures_.size())) return;
    measures_[static_cast<size_t>(measureIdx)] = measure;
}

////////////////////////////////////////////////////

//factory
//简单工厂函数createTrack：统一收口乐器类型到具体音轨子类的映射
std::unique_ptr<Track> createTrack(InstrumentKind kind,
                                   const std::string& name,
                                   int measureCount,
                                   int slotsPerBar) {
    if (kind == InstrumentKind::DrumKit) {
        return std::make_unique<DrumTrack>(name, measureCount, slotsPerBar);
        //隐式向上转型为基类指针
    }
    return std::make_unique<StringTrack>(kind, name, measureCount, slotsPerBar);
    //同样向上转型为基类指针返回

    //工厂函数已经根据订单在堆上实际创建了对应的派生类对象，并返回了指向这个对象的派生类指针，隐式转化成基类指针返回
}

///////////
//SongModel成员定义：将整首歌的领域对象打包成对外只读快照SongSnapshot
SongSnapshot SongModel::buildSnapshot() const {
    SongSnapshot snap;
    //先拷贝歌曲级公共数据
    snap.title = title;
    snap.bpm = bpm;
    snap.beatsPerBar = beatsPerBar;
    snap.slotsPerBar = slotsPerBar;
    snap.measureCount = measureCount;
    snap.metronomeEnabled = metronomeEnabled;

    /////////////////////

    snap.tracks.reserve(tracks.size());
    //已知音轨数量，提前使用vector的函数reserve预分配容量，避免push_back途中多次扩容搬家
    //reserve在第6讲的和实践文档补充中出现
    for (const auto& track : tracks) {//const auto&避免拷贝unique_ptr（unique_ptr本身也禁止拷贝）
        if (track) {//避免空指针解引用
            snap.tracks.push_back(track->buildSnapshot());//运行时多态：自动调用StringTrack或DrumTrack各自的buildSnapshot
        }
    }
    return snap;//返回值优化以后，这里一次拷贝都不发生，直接移动构造。不用担心值返回
}

///////////
//SongModel深拷贝：因成员tracks持有不可拷贝的unique_ptr，必须通过多态clone()逐轨在堆上重建副本
SongModel SongModel::clone() const {
    SongModel copy;
    copy.title = title;
    copy.bpm = bpm;
    copy.beatsPerBar = beatsPerBar;
    copy.slotsPerBar = slotsPerBar;
    copy.measureCount = measureCount;
    copy.metronomeEnabled = metronomeEnabled;
    copy.tracks.reserve(tracks.size());//同样先预分配容量
    for (const auto& track : tracks) {
        if (track) {
            copy.tracks.push_back(track->clone());//多态克隆：每条轨在堆上复制自身并返回新的unique_ptr<Track>
        }
    }
    return copy;//按值返回局部变量触发移动语义/NRVO，同上
}

}