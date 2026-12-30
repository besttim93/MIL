# MIL 資料結構與解析器說明書 (DATA Loader)

本文件依據原版 `MIL_decompiled.c` 及現有 `mil_reconstructed.h` 規範，整理出 `DATA/` 目錄下各核心資料檔的 C 語言結構體（Struct）與載入器設計。

## 1. 核心資料格式與結構體

### 1.1 地圖網格 (`RPIC-xx`)
- **大小**：180 × 180 = 32,400 bytes。
- **結構**：
  ```c
  typedef struct {
      uint8_t tiles[180 * 180];
  } MilMapData;
  ```

### 1.2 屬性與事件矩陣 (`RATR-xx`)
- **大小**：180 × 180 × 2 = 72,000 bytes。
- **結構**：
  ```c
  typedef struct {
      uint8_t kind;      // 類型（如地形阻擋、轉場 0x41/0x42、事件等）
      uint8_t parameter; // 參數（如轉場目標參數、疊圖索引等）
  } MilAttributeCell;

  typedef struct {
      MilAttributeCell cells[180][180];
  } MilAttributeData;
  ```

### 1.3 靜止與動態人物紀錄 (`TALK_DAT`)
- **大小**：每場景 2170 bytes（含計數、人物紀錄與對話索引）。
- **結構**：
  ```c
  typedef struct {
      uint16_t npc_count;
      struct {
          uint16_t kind;          // 類型 (1 = 靜止人物)
          uint16_t x, y;          // 圖格座標
          uint16_t behavior_param;// 行為參數
          uint16_t direction;     // 面向 (0上, 1下, 2左, 3右)
          uint16_t frame;         // 影格狀態
          uint16_t rst_offset;    // RST 圖集偏移
          uint16_t dialogue_idx;  // 對話索引
      } npcs[40];
  } MilTalkDatHeader;
  ```

## 2. 獨立載入器實作範例
參考現有 `mil_sdl.c` 中的檔案讀取模式，所有載入器皆採用標準 `fopen` / `fread` 二進位讀取，確保跨平台相容性。
