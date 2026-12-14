#pragma once

#include "DataTypes.h"

#include <memory>
#include <string>
#include <vector>

namespace tabgroove {//定义namespace

// 无状态领域辅助函数：按乐器类型返回默认空弦 MIDI 音高与弦数
std::vector<int> defaultTuningForKind(InstrumentKind kind);//返回一组整形数据，表示默认的音高
int stringCountForKind(InstrumentKind kind);
//
// 抽象基类：所有音轨的公共属性与运行时多态接口
class Track {
public:
    Track(InstrumentKind kind, std::string name);//构造的基本信息，乐器类型+名称
    virtual ~Track() = default;//虚析构函数

    // 禁止通过基类值语义直接拷贝，避免对象切片；多态拷贝统一走 clone()
    Track(Track&&) = delete;//禁用移动构造
    Track& operator=(Track&&) = delete;//禁用移动赋值

    // 公共属性访问器（非虚函数，复用所有音轨共性）
    const std::string& name() const { return name_; }
    
    void setName(std::string name) { name_ = std::move(name); }
    //这里兼顾传参数为右值和左值，避免重载

    InstrumentKind kind() const { return kind_; }

    float volume() const { return volume_; }
    void setVolume(float volume0To1);

    bool isMuted() const { return muted_; }
    void setMuted(bool muted) { muted_ = muted; }

    bool isSoloed() const { return soloed_; }
    void setSoloed(bool soloed) { soloed_ = soloed; }

    bool isEffectEnabled(EffectKind effect) const;//查询某个效果的开或关
    void setEffectEnabled(EffectKind effect, bool enabled);//设置某个效果的开或关
//纯虚函数，多态接口：消除门面层中的 if (kind == DrumKit) 分支,原来使用ifelse判断轨道类型并各自实现添加小节等逻辑
    virtual int measureCount() const = 0;
    virtual void addMeasure(int slotsPerBar) = 0;
    virtual void removeLastMeasure() = 0;
    virtual void resizeSlotsPerBar(int newSlotsPerBar) = 0;//修改拍号
    virtual TrackSnapshot buildSnapshot() const = 0;
    virtual std::unique_ptr<Track> clone() const = 0;//向派生类申请拷贝，并返回拷贝得到的智能指针

protected:
    // 仅允许派生类，在实现clone()时，拷贝基类公共成员
    Track(const Track&) = default;
    Track& operator=(const Track&) = default;

    void fillCommonSnapshot(TrackSnapshot& snap) const;
    //用于派生类在填写tracksnapshot时的助手工具

private:
    std::string name_;
    InstrumentKind kind_;
    float volume_ = 0.8f;
    bool muted_ = false;
    bool soloed_ = false;
    bool overdriveEnabled_ = false;
    bool delayEnabled_ = false;
    bool lowPassEnabled_ = false;
};

//弦乐音轨（木吉他 / 电吉他 / 电贝斯）：维护 N 弦 x M 格二维数组与同弦单音不变量
class StringTrack final : public Track {
public:
    StringTrack(InstrumentKind kind, std::string name, int measureCount, int slotsPerBar);

    int stringCount() const { return stringCount_; }
    const std::vector<int>& tuningMidi() const { return tuningMidi_; }

    int measureCount() const override { return static_cast<int>(measures_.size()); }
    void addMeasure(int slotsPerBar) override;
    void removeLastMeasure() override;
    void resizeSlotsPerBar(int newSlotsPerBar) override;
    TrackSnapshot buildSnapshot() const override;
    std::unique_ptr<Track> clone() const override;

    // 弦乐专属操作：保证同弦单音截断、不跨小节裁剪与品位 0..24 边界合法性
    bool setNote(int measureIdx, int slotIdx, int stringIdx,
                 int fret, int durationSteps, Articulation tech);
    bool clearNote(int measureIdx, int slotIdx, int stringIdx);
    StringNoteData noteAt(int measureIdx, int slotIdx, int stringIdx) const;
    std::vector<StringNoteData> stringRow(int measureIdx, int stringIdx) const;
    void restoreStringRow(int measureIdx, int stringIdx, const std::vector<StringNoteData>& row);

private:
    static StringMeasureData makeEmptyMeasure(int stringCount, int slotsPerBar);

    int stringCount_ = 6;
    std::vector<int> tuningMidi_;
    std::vector<StringMeasureData> measures_;
};

// 爵士鼓音轨：维护 M 格 x 变长鼓件口袋的锯齿数组，以及同槽开/闭镲互斥不变量
class DrumTrack final : public Track {
public:
    DrumTrack(std::string name, int measureCount, int slotsPerBar);

    int measureCount() const override { return static_cast<int>(measures_.size()); }
    void addMeasure(int slotsPerBar) override;
    void removeLastMeasure() override;
    void resizeSlotsPerBar(int newSlotsPerBar) override;
    TrackSnapshot buildSnapshot() const override;
    std::unique_ptr<Track> clone() const override;

    // 鼓轨专属操作：同槽闭镲与开镲自动互斥，同鼓件覆盖更新力度
    bool setHit(int measureIdx, int slotIdx, DrumPiece piece, VelocityLevel vel);
    bool clearHit(int measureIdx, int slotIdx, DrumPiece piece);
    bool clearMeasure(int measureIdx, int slotsPerBar);
    std::vector<DrumHitData> hitsAt(int measureIdx, int slotIdx) const;
    void restoreSlotHits(int measureIdx, int slotIdx, const std::vector<DrumHitData>& hits);
    DrumMeasureData measureAt(int measureIdx) const;
    void restoreMeasure(int measureIdx, const DrumMeasureData& measure);

private:
    static DrumMeasureData makeEmptyMeasure(int slotsPerBar);

    std::vector<DrumMeasureData> measures_;
};

// 简单工厂函数：根据乐器类型创建对应的多态音轨对象
std::unique_ptr<Track> createTrack(InstrumentKind kind,
                                   const std::string& name,
                                   int measureCount,
                                   int slotsPerBar);

// 歌曲领域模型：组合管理多条多态音轨，并负责生成对外只读快照
struct SongModel {
    std::string title = "Untitled";
    int bpm = 120;
    int beatsPerBar = 4;
    int slotsPerBar = 16;
    int measureCount = 4;
    bool metronomeEnabled = false;
    std::vector<std::unique_ptr<Track>> tracks;

    SongSnapshot buildSnapshot() const;
    SongModel clone() const;
};

} // namespace tabgroove
