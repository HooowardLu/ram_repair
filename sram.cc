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

#include "./argparse.h"

using namespace std;


class Sram {
public:
    Sram(uint32_t row, uint32_t column, uint32_t nredundency_column):
    nrow_(row),
    ncolumn_(column),
    nredundency_column_(nredundency_column),
    bits_(row * column, 0),
    nbytes_(nrow_ * ncolumn_ / 8),
    repair_tab_(ncolumn_, -1) {
        for (auto i = 0; i < nredundency_column; i++) {
            vector<bool> re_col(row, 0);
            redundency_bits_.push_back(re_col);
        }
        bits_[31] = 1;
        bits_[0] = 1;
        bits_[1] = 1;
        bits_[2] = 1;
        bits_[5] = 1;
    }

    // print bit value
    bool operator()(uint32_t r, uint32_t c) {
        bool res = bits_[r*ncolumn_ + c];
    
        if (errcolumn_inj_mask_ | (1 << c)) {
            printf("[locate](%u, %u) Hit bad, ");
            bits_[r*ncolumn_ + c] = !bits_[r*ncolumn_ + c]; // force emu the HW bit flip
            if (repaired_) {
                if (repair_tab_[c] != -1) {
                    redundency_bits_[repair_tab_[c]][r] = 1; //visable mark
                    res = redundency_bits_[repair_tab_[c]][r];
                    printf("muxing %u->%u\n", r, c, c, repair_tab_[c]);
                } else {
                    printf("can't be repaired.\n", r, c);
                }
            }
        } else {
            res = bits_[r*ncolumn_ + c];
            printf("[locate](%u, %u) = %u\n", r, c, res);
        } 
        
        return res;
    }

    // print byte value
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

    // void operator()(uint32_t address, uint32_t value) {
        
    // }

    void printSram (char &&arg) {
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
        cout << "==============Injecting bad bits================" << endl;
        for (auto &e: errbit_tab_) {
            auto &[er, ec] = e;
            printf("(%u, %u)\n", er, ec);
            bits_[er * ncolumn_ + ec] = 1;
            errcolumn_inj_mask_ |= 1 << ec;
        }
        printf("errcolumn_inj: 0b%032b\n", errcolumn_inj_mask_);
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
                    printf("[mbist] Warning: column %u can't be repaired\n", i);
                } else {
                    repair_tab_[i] = redundency_col++;
                    errcolumn_repaired_mask_ |= (1 << i);
                }
            }
        }
        printf("[mbist] errcolumn_repaired: 0b%032b\n", errcolumn_repaired_mask_);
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

// void printCmd(Sram &s) {
//     string arg;
//     cin >> arg;
//     switch (arg) {

//     }
// }

int main () {
	Sram s(8, 32, 3);
    cout << s(0, 31) << endl;
    s.errorInject(
        {
            {3, 2},
            {4, 2},
            {5, 4},
            {5, 5}, // can't be repaired
            {5, 6}, // can't be repaired
        }
    );
    s.mbist();
    cout << s(3, 2) << endl;
    cout << s(5, 4) << endl;
    // cout << s(5, 6) << endl;
    // s.printSram('h');
    // cout << s(5, 6) << endl;
    while (true) {
        string cmd;
        // cout << ">>";
        cin >> cmd;
        if (cmd == "psram") {
            s.printSram('h');
            s.printSram('p');
        }
    }
	s.printSram('h');
	return 0;
}
