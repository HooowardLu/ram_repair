#include <iostream>
#include <stdio.h>
#include <cstdint>
#include <vector>
#include <set>
#include <ranges>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstddef>
#include <assert.h>
#include <functional>
#include <format>

using namespace std;


class Sram {
public:
    Sram(uint32_t row, uint32_t column, uint32_t nredundency_column):
    nrow_(row),
    ncolumn_(column),
    nredundency_column_(nredundency_column),
    bits_(row * column, 0),
    nbytes_(nrow_ * ncolumn_ / 8),
    repair_mux_tab_(ncolumn_, 0xdeadbeef) {
        for (auto i = 0; i < nredundency_column; i++) {
            vector<bool> re_col(row, 0);
            redundency_bits_.push_back(re_col);
        }
        printf("================sram created================\n");
        printf("row: %u\n", nrow_);
        printf("column: %u\n", ncolumn_);
        printf("capacity: %u bytes\n", nbytes_);
        printf("redundency column: %u\n", nredundency_column);
        printf("============================================\n");
    }

    // read bit value
    bool readb(uint32_t r, uint32_t c) {
        bool res = bits_[r*ncolumn_ + c];

        if (repaired_) {
            if (errcolumn_inj_mask_ & (1 << c)) {
                printf("[rbit-A](%u, %u) Hit bad column. ", r, c);
                if (repair_mux_tab_[c] != 0xdeadbeef) {
                    res = redundency_bits_[repair_mux_tab_[c]][r];
                    printf("Muxing %u->%u.\n", c, repair_mux_tab_[c]);
                } else {
                    printf("Can't be repaired. Read bad\n");
                }
            } else {
                printf("[rbit-A](%u, %u) = %u\n", r, c, res);
            }
        } else { // before mbist
            bool hitbad = errbit_tab_.find({r, c}) != errbit_tab_.end();
            if (!hitbad) {
                printf("[rbit-B](%u, %u) = %u\n", r, c, res);
            } else {
                printf("[rbit-B](%u, %u) Hit bad column.\n", r, c);
            }
        }
        return res;
    }

    // write bit value
    void writeb(uint32_t r, uint32_t c, bool b) {
        if (repaired_) {
            if (errcolumn_inj_mask_ & (1 << c)) {
                printf("[wbit-A](%u, %u) Hit bad column. ", r, c);
                if (repair_mux_tab_[c] != 0xdeadbeef) {
                    redundency_bits_[repair_mux_tab_[c]][r] = b;
                    printf("Muxing %u->%u.\n", c, repair_mux_tab_[c]);
                } else {
                    printf("Can't be repaired, write fail.\n");
                }
            } else {
                bits_[r*ncolumn_ + c] = b;
                printf("[wbit-A](%u, %u) = %u\n", r, c, b);
            }
        } else { // before mbist
            bool hitbad = errbit_tab_.find({r, c}) != errbit_tab_.end();
            if (!hitbad) {
                bits_[r*ncolumn_ + c] = b;
                printf("[wbit-B](%u, %u) = %u\n", r, c, b);
            } else {
                printf("[wbit-B](%u, %u) Hit bad column, write fail.\n", r, c);
            }
        }
    };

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
        printf("[wbyte] %u, %u, [0x%x]=0x%x\n", r, c, address, value);

        vector<bool> vv;
        for (auto i = 0; i < 8; i++) {
            bool b = value & 1;
            value = value >> 1;
            writeb(r, c + i, b);
        }
    }

    void print(char &arg) {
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

    void errorInject(set<pair<uint32_t, uint32_t>> &&err_tbl) {
        errbit_tab_ = move(err_tbl);
        for (auto &e: errbit_tab_) {
            auto &[er, ec] = e;
            printf("[einj] Inject (%u, %u).\n", er, ec);
            bits_[er * ncolumn_ + ec] = 1;
            errcolumn_inj_mask_ |= 1 << ec;
        }
        printf("[einj] errcolumn_inj: 0b%032b\n", errcolumn_inj_mask_);
    }

    void mbist() {
        uint32_t redundency_col = 0;
        // run march, errcolumn_det_mask_ = errcolumn_inj_mask_;
        cout << "[mbist] march start" << endl;
        for (auto r = 0; r < nrow_; r++) {
            for (auto c = 0; c < ncolumn_; c++) {
                /*
                ‌↑ w0‌：升序全写 0，建立初始背景。
                ‌↑ r0, w1‌：升序读 0 校验，再写 1。
                ‌↑ r1, w0‌：升序读 1 校验，再写 0。
                ‌↓ r0, w1‌：降序读 0 校验，再写 1。
                ‌↓ r1, w0‌：降序读 1 校验，再写 0。
                ‌↑ r0‌：升序读 0 收尾校验。
                */
                printf("[mbist] march (%u, %u)\n", r, c);
                try {
                    auto check = [&](bool val) {
                        writeb(r, c, val);
                        auto read_val = readb(r, c);
                        if (read_val != val) {
                            throw runtime_error(format("[mbist] Read mismatch. ({}!={})", read_val, val));
                        }
                    };
                    check(0);
                    check(1);
                    check(0);
                    check(1);
                    check(0);
                    cout << "[OK]" << endl;
                } catch (const std::exception& e) {
                    std::cout << e.what() << std::endl;
                    errcolumn_det_mask_ |= (1U << c);
                }
            }
        }
        cout << "[mbist] march end" << endl;
        printf("[mbist] errcolumn_inj: 0b%032b\n", errcolumn_inj_mask_);
        printf("[mbist] errcolumn_det: 0b%032b\n", errcolumn_det_mask_);
        assert(errcolumn_det_mask_ == errcolumn_inj_mask_);

        for (uint32_t i = 0; i < ncolumn_; i++) {
            if (errcolumn_det_mask_ & (1 << i)) {
                if (redundency_col > nredundency_column_ - 1) {
                    printf("[mbist] Warning! Column %u can't be repaired.\n", i);
                } else {
                    repair_mux_tab_[i] = redundency_col++;
                    errcolumn_repaired_mask_ |= (1 << i);
                }
            }
        }
        printf("[mbist] errcolumn_repaired: 0b%032b\n", errcolumn_repaired_mask_);
        cout << "[mbist] final repair muxing(old col, new col):" << endl;
        for (uint32_t i = 0; i < repair_mux_tab_.size(); i++) {
            if (repair_mux_tab_[i] != 0xdeadbeef) {
                printf("(0x%x, 0x%x)\n", i, repair_mux_tab_[i]);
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
    set<std::pair<uint32_t, uint32_t>> errbit_tab_;
    uint32_t errcolumn_inj_mask_ = 0;
    uint32_t errcolumn_det_mask_ = 0;
    uint32_t errcolumn_repaired_mask_ = 0;
    vector<uint32_t> repair_mux_tab_; // k = [old_col], v = new_col
    bool repaired_ = false;

    pair<int, int> address2rc(uint32_t address) const {
        uint32_t bit_index = address * 8;
        uint32_t r = bit_index / ncolumn_;
        uint32_t c = bit_index % ncolumn_; // c_end = c + 7;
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

    sram.errorInject(
        {
            {3, 2}, // --> 0
            {4, 2}, // --> 0
            {5, 4}, // --> 1
            {5, 5}, // --> 2
            {5, 6}, // can't be repaired
        }
    );

    while (true) {
        string input, arg1;
        cout << "$";
        getline(cin, input);
        stringstream ss(input);
        ss >> arg1;

        if (arg1 == "mbist") {
            sram.mbist();
        } else if (arg1 == "w") {
            string address, value;
            ss >> address >> value;
            sram(stoul(address, nullptr, 0), stoul(value, nullptr, 0));
        } else if (arg1 == "r") {
            string address;
            ss >> address;
            printf("0x%lx = 0x%lx\n", stoul(address, nullptr, 0), sram(stoul(address, nullptr, 0)));
        } else if (arg1 == "p") {
            string arg2;
            ss >> arg2;
            sram.print(arg2[1]);
        } else if (arg1 == "q") {
            break;
        } else {
            cout << "Invalid arg: " << arg1 << endl;
        }
    }
    // cout << sram.locate(0, 31) << endl;
    // cout << sram.locate(3, 2) << endl;
    // cout << sram.locate(5, 4) << endl;
    // sram.print('h');
    // sram(0x14, 0x1c);
	// sram.print('h');
	return 0;
}
