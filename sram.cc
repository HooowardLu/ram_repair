#include <iostream>
#include <stdio.h>
#include <cstdint>
#include <vector>
#include <ranges>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstddef>
#include <assert.h>
#include <functional>

using namespace std;


class Sram {
public:
    Sram(uint32_t row, uint32_t column, uint32_t nredundency_column):
    nrow_(row),
    ncolumn_(column),
    nredundency_column_(nredundency_column),
    bits_(row * column, 0),
    nbytes_(nrow_ * ncolumn_ / 8),
    repair_tab_(ncolumn_, 0xdeadbeef) {
        for (auto i = 0; i < nredundency_column; i++) {
            vector<bool> re_col(row, 0);
            redundency_bits_.push_back(re_col);
        }
    }

    // read bit value
    bool locate(uint32_t r, uint32_t c) {
        bool res;

        if (errcolumn_det_mask_ & (1 << c)) {
            printf("[locate](%u, %u) Hit bad column. ", r, c);
            res = bits_[r*ncolumn_ + c];
            if (repaired_) {
                if (repair_tab_[c] != 0xdeadbeef) {
                    res = redundency_bits_[repair_tab_[c]][r];
                    printf("Muxing %u->%u.\n", c, repair_tab_[c]);
                } else {
                    printf("Can't be repaired.\n");
                }
            } else {
                printf("Not been repaired.\n");
            }
        } else {
            res = bits_[r*ncolumn_ + c];
            printf("[locate](%u, %u) = %u\n", r, c, res);
        }

        return res;
    }

    // read byte value
    uint32_t operator()(uint32_t address) const {
        auto [r, c] = address2rc(address);
        uint32_t index = r * ncolumn_ + c;
        std::vector<uint32_t> vv(bits_.begin() + index, bits_.begin() + index + 7);
        // ranges::reverse(vv);
        uint32_t res = 0;
        for (auto i = 0; i < vv.size(); i++)
            res += vv[i] ? (1 << i) : 0;
        return res;
    }

    void operator()(uint32_t address, uint8_t value) {
        auto [r, c] = address2rc(address);
        uint32_t index = r * ncolumn_ + c;
        printf("[wbyte] %u, %u, [0x%x]=0x%x\n", r, c, address, value);

        function<void(uint32_t, uint32_t, bool)> writeBit = [&](uint32_t r, uint32_t c, bool b) {
            if (errcolumn_det_mask_ & (1 << c)) {
                printf("[wbit](%u, %u) Hit bad column. ", r, c);
                if (repaired_) {
                    if (repair_tab_[c] != 0xdeadbeef) {
                        redundency_bits_[repair_tab_[c]][r] = b;
                        printf("Muxing %u->%u.\n", c, repair_tab_[c]);
                    } else {
                        printf("Can't be repaired.\n");
                    }
                } else {
                    printf("Not been repaired.\n");
                }
            } else {
                bits_[r*ncolumn_ + c] = b;
                printf("[wbit](%u, %u) = %u\n", r, c, b);
            }
        };

        vector<bool> vv;
        for (auto i = 0; i < 8; i++) {
            bool b = value & 1;
            value = value >> 1;
            writeBit(r, c + i, b);
        }
    }

    void print(char &&arg) {
        if (arg == 'h') {
            for (uint32_t address = 0; address < nbytes_; address++) {
                cout << printByte(address);
                if ((address % 4) == 3) {
                    // print redundency columns
                    auto [r, c] = address2rc(address);
                    for (auto j = 0; j < nredundency_column_; j++) {
                        cout << redundency_bits_[j][r] << " ";
                    }
                    cout << endl;
                }
            }
            cout << endl;
        } else if (arg == 'p') {
            for (auto i: bits_) {
                cout << i;
            }
            cout << endl;
        }
    }

    void errorInject(vector<pair<uint32_t, uint32_t>> &&err_tbl) {
        errbit_tab_ = move(err_tbl);
        for (auto &e: errbit_tab_) {
            auto &[er, ec] = e;
            printf("[errinj] Inject (%u, %u).\n", er, ec);
            bits_[er * ncolumn_ + ec] = 1;
            errcolumn_inj_mask_ |= 1 << ec;
        }
        printf("[errinj] errcolumn_inj: 0b%032b\n", errcolumn_inj_mask_);
    }

    void mbist() {
        uint32_t redundency_col = 0;
        errcolumn_det_mask_ = errcolumn_inj_mask_; // get errcolumn_inj_mask_ directly
        printf("[mbist] errcolumn_inj: 0b%032b\n", errcolumn_inj_mask_);
        printf("[mbist] errcolumn_det: 0b%032b\n", errcolumn_det_mask_);
        assert(errcolumn_det_mask_ == errcolumn_inj_mask_);
        for (uint32_t i = 0; i < ncolumn_; i++) {
            if (errcolumn_det_mask_ & (1 << i)) {
                if (redundency_col > nredundency_column_ - 1) {
                    printf("[mbist] Warning! Column %u can't be repaired.\n", i);
                } else {
                    repair_tab_[i] = redundency_col++;
                    errcolumn_repaired_mask_ |= (1 << i);
                }
            }
        }
        printf("[mbist] errcolumn_repaired: 0b%032b\n", errcolumn_repaired_mask_);
        cout << "[mbist] final repair table(old col, new col):" << endl;
        for (uint32_t i = 0; i < repair_tab_.size(); i++) {
            if (repair_tab_[i] != 0xdeadbeef) {
                printf("(0x%x, 0x%x)\n", i, repair_tab_[i]);
            }
        }
        repaired_ = true;
    }

private:
    uint32_t nrow_;
    uint32_t ncolumn_;
    vector<bool> bits_;
    uint32_t nredundency_column_;
    vector<vector<bool>> redundency_bits_;
    uint32_t nbytes_ = 0;
    vector<pair<uint32_t, uint32_t>> errbit_tab_;
    uint32_t errcolumn_inj_mask_ = 0;
    uint32_t errcolumn_det_mask_ = 0;
    uint32_t errcolumn_repaired_mask_ = 0;
    vector<uint32_t> repair_tab_; // k = [old_col], v = new_col
    bool repaired_ = false;

    pair<int, int> address2rc(uint32_t address) const {
        uint32_t bit_index = address * 8;
        // printf("address:0x%x, bit_index:%d\n", address, bit_index);
        uint32_t r = bit_index / ncolumn_;
        uint32_t c = bit_index % ncolumn_; // c_end = address % ncolumn_ + 7;
        return pair<int, int>({r, c});
    }

    string printByte(uint32_t address) const {
        stringstream ss;
        auto [r ,c] = address2rc(address);
        uint32_t index = r * ncolumn_ + c;
        std::vector<uint32_t> vv(bits_.begin() + index, bits_.begin() + index + 8);
        ranges::reverse(vv);
        ss << "0x" << hex << setfill('0') << setw(8) << address << ": ";
        for (auto &t: vv) {
            ss << t << " ";
        }
        ss << "\t";

        return ss.str();
    }
};

int main () {
	Sram sram(8, 32, 3);
    cout << sram.locate(0, 31) << endl;
    sram.errorInject(
        {
            {3, 2}, // --> 0
            {4, 2}, // --> 0
            {5, 4}, // --> 1
            {5, 5}, // --> 2
            {5, 6}, // can't be repaired
        }
    );
    sram.mbist();
    cout << sram.locate(3, 2) << endl;
    cout << sram.locate(5, 4) << endl;
    sram.print('h');
    sram(0x14, 0x1c);
	sram.print('h');
	return 0;
}
