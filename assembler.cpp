#include <bits/stdc++.h>
using namespace std;

struct Instr {
    int  opcode;
    bool operand;
    int  type; // 0=none, 1=direct, 2=offset
};

struct Line {
    string label;
    string ins;
    string op;
    bool   extra = false; // true if there is an extra token after the operand
};

// opcode table — keys are case-sensitive: SET and HALT uppercase, rest lowercase
map<string, Instr> inst = {
    {"ldc",    {0,  true,  1}},
    {"adc",    {1,  true,  1}},
    {"ldl",    {2,  true,  2}},
    {"stl",    {3,  true,  2}},
    {"ldnl",   {4,  true,  2}},
    {"stnl",   {5,  true,  2}},
    {"add",    {6,  false, 0}},
    {"sub",    {7,  false, 0}},
    {"shl",    {8,  false, 0}},
    {"shr",    {9,  false, 0}},
    {"adj",    {10, true,  1}},
    {"a2sp",   {11, false, 0}},
    {"sp2a",   {12, false, 0}},
    {"call",   {13, true,  2}},
    {"return", {14, false, 0}},
    {"brz",    {15, true,  2}},
    {"brlz",   {16, true,  2}},
    {"br",     {17, true,  2}},
    {"HALT",   {18, false, 0}},
    {"data",   {-1, true,  1}},
    {"SET",    {-2, true,  1}}  // handled specially, never emitted directly
};

// symbol table: label -> address
map<string, int> sym;

// tracks which labels were declared via data or SET
set<string> dataDeclared;
set<string> dataOnly;     // only labels from explicit `data` directives, never modified after pre-scan
set<string> setDeclared;

// warnings and errors collected during assembly
vector<pair<int,string>> warnings;
vector<pair<int,string>> errors;

// the final list of instructions to emit in pass2
struct EmitEntry {
    int    pc;
    string ins;
    string op;
    string label; // label that was on this line, if any
};

vector<EmitEntry> emitList;

// raw source lines
vector<string> lines;

int  pc        = 0;
bool haltFound = false;
map<string,int> usedLabels; // label name -> first line it was used on

// trim whitespace from both ends
string trim(const string& s) {
    int i = 0, j = (int)s.size() - 1;
    while (i < (int)s.size() && isspace(s[i])) i++;
    while (j >= 0 && isspace(s[j])) j--;
    if (i > j) return "";
    return s.substr(i, j - i + 1);
}

// label must start with a letter, rest can be alphanumeric or underscore
bool validLabel(const string& s) {
    if (s.empty() || !isalpha(s[0])) return false;
    for (char c : s)
        if (!isalnum(c) && c != '_') return false;
    return true;
}

// try to parse string as a number (decimal, hex 0x, octal 0)
bool isNumber(const string& s, int& out) {
    if (s.empty()) return false;
    try {
        size_t pos = 0;
        out = stoi(s, &pos, 0);
        // must consume the entire string - "08ge" partially parses to 0 but pos != s.size()
        return pos == s.size();
    } catch (...) {
        return false;
    }
}

// strip comment and split line into label / mnemonic / operand
Line parseLine(const string& raw) {
    Line r;
    string s = raw;

    size_t sc = s.find(';');
    if (sc != string::npos) s = s.substr(0, sc);
    s = trim(s);

    size_t colon = s.find(':');
    if (colon != string::npos) {
        r.label = trim(s.substr(0, colon));
        s = trim(s.substr(colon + 1));
    }

    istringstream ss(s);
    string tok;
    vector<string> toks;
    while (ss >> tok) toks.push_back(tok);

    if (toks.size() > 0) r.ins = toks[0];
    if (toks.size() > 1) r.op  = toks[1];
    if (toks.size() > 2) r.extra = true; // extra token after operand

    return r;
}

// emit a single instruction into emitList, used by SET expansion and pass2
void emitOne(int loc, const string& ins, const string& op, const string& label = "") {
    emitList.push_back({loc, ins, op, label});
}

// handles the SET instruction
// if the label hasn't been declared via `data` before, treat this SET as a data word in place (return true)
// if it has been declared with `data`, expand into the 10-instruction runtime store sequence
bool handleSet(const string& labelName, const string& valStr, int lineNum, int offset) {
    if (labelName.empty()) {
        errors.push_back({lineNum, "Missing label name for SET instruction"});
        return false;
    }
    if (valStr.empty()) {
        errors.push_back({lineNum, "Missing operand for SET instruction"});
        return false;
    }
    int val = 0;
    if (!isNumber(valStr, val)) {
        errors.push_back({lineNum, "SET operand is not a number: " + valStr});
        return false;
    }

    // first time this label is seen via SET — treat as a data word in place
    if (!dataOnly.count(labelName)) return true;

    // expand SET into 10 instructions that store val into memory at labelName+offset
    emitOne(pc++, "adj",  "2");
    emitOne(pc++, "stl",  "-1");
    emitOne(pc++, "stl",  "0");
    emitOne(pc++, "ldc",  valStr);
    emitOne(pc++, "ldc",  labelName);
    emitOne(pc++, "adc",  to_string(offset));
    emitOne(pc++, "stnl", "0");
    emitOne(pc++, "ldl",  "0");
    emitOne(pc++, "ldl",  "-1");
    emitOne(pc++, "adj",  "-2");

    return false;
}

// pass 1: build symbol table and count pc for each instruction
void pass1(ofstream& log) {
    pc = 0;

    // pre-scan: collect only labels declared with explicit `data` directive
    // dataOnly is a snapshot never modified after this — used to decide SET behaviour
    for (auto& raw : lines) {
        Line l = parseLine(raw);
        if (l.ins == "data" && !l.label.empty()) {
            dataDeclared.insert(l.label);
            dataOnly.insert(l.label);
        }
    }

    int cnt = 0;      // instructions since last label, used for SET array offset
    string prev = ""; // last seen label name

    for (int i = 0; i < (int)lines.size(); i++) {
        int lineNum = i + 1;
        Line l = parseLine(lines[i]);

        if (l.ins.empty() && l.label.empty()) continue;

        // handle label declaration
        if (!l.label.empty()) {
            if (!validLabel(l.label)) {
                errors.push_back({lineNum, "Bogus label name: " + l.label});
            } else if (sym.count(l.label)) {
                errors.push_back({lineNum, "Duplicate label definition: " + l.label});
            } else {
                sym[l.label] = pc;
            }
            prev = l.label;
            cnt  = 0;
        } else {
            cnt++;
        }

        if (l.ins.empty()) continue;

        // normalize to lowercase except SET and HALT which stay uppercase to match the table
        string mn = l.ins;
        string mnLower = mn;
        transform(mnLower.begin(), mnLower.end(), mnLower.begin(), ::tolower);
        if (mnLower != "set" && mnLower != "halt") mn = mnLower;

        if (!inst.count(mn)) {
            errors.push_back({lineNum, "Bogus mnemonic: " + l.ins});
            pc++;
            continue;
        }

        if (mn == "SET") {
            // if handleSet returns true, this is a first-time data declaration
            bool isDataDecl = handleSet(prev, l.op, lineNum, cnt);
            if (isDataDecl) {
                sym[prev] = pc;
                dataDeclared.insert(prev);
                pc++;
            }
            // either way, don't emit SET itself
            continue;
        }

        bool needsOperand = inst[mn].operand;

        // check for extra token after operand (e.g. ldc 5, 6)
        if (l.extra)
            errors.push_back({lineNum, "Extra operand on end of line"});

        // check missing operand
        if (needsOperand && l.op.empty())
            errors.push_back({lineNum, "Missing operand for: " + mn});

        // check unexpected operand (e.g. add 5)
        if (!needsOperand && !l.op.empty())
            errors.push_back({lineNum, "Unexpected operand for: " + mn});

        // validate the operand is a number or valid label name
        if (needsOperand && !l.op.empty()) {
            int dummy = 0;
            if (!isNumber(l.op, dummy) && !validLabel(l.op))
                errors.push_back({lineNum, "Not a number or valid label: " + l.op});
        }

        // track label uses so we can check they are all declared
        if (needsOperand && !l.op.empty() && validLabel(l.op))
            usedLabels.insert({l.op, lineNum});

        if (mn == "HALT") haltFound = true;

        pc++;
    }

    // check all used labels were declared
    for (auto& p : usedLabels) {
        if (!sym.count(p.first))
            errors.push_back({p.second, "No such label: " + p.first});
    }

    // warn about labels that were declared but never used
    for (auto& p : sym) {
        if (!usedLabels.count(p.first))
            warnings.push_back({p.second, "Label declared but never used: " + p.first});
    }

    if (!haltFound)
        warnings.push_back({0, "HALT instruction not found"});
}

// resolve an operand string to an integer value
// handles labels, decimal, hex (0x), octal (0)
// if it's a branch/offset instruction, subtracts (location + 1)
bool resolveOperand(const string& op, int location, bool isOffset,
                    int& out, int lineNum, ofstream& log) {
    if (sym.count(op)) {
        out = sym[op];
        if (isOffset) out -= (location + 1);
        return true;
    }
    int val = 0;
    if (isNumber(op, val)) {
        out = val;
        return true;
    }
    errors.push_back({lineNum, "No such label or invalid operand: " + op});
    return false;
}

// pass 2: generate machine code and listing file
void pass2(ofstream& obj, ofstream& lst, ofstream& log) {
    pc = 0;
    emitList.clear();

    int cnt = 0;
    string prev = "";

    for (int i = 0; i < (int)lines.size(); i++) {
        Line l = parseLine(lines[i]);

        if (l.ins.empty() && l.label.empty()) continue;

        if (!l.label.empty()) { prev = l.label; cnt = 0; }
        else                  { cnt++; }

        // label on its own line — emit a listing entry with address but no machine code
        if (l.ins.empty()) {
            if (!l.label.empty())
                emitOne(pc, "", "", l.label);
            continue;
        }

        // normalize mnemonic the same way as pass1
        string mn = l.ins;
        string mnLower = mn;
        transform(mnLower.begin(), mnLower.end(), mnLower.begin(), ::tolower);
        if (mnLower != "set" && mnLower != "halt") mn = mnLower;

        if (!inst.count(mn)) continue; // already errored in pass1

        if (mn == "SET") {
            int val = 0;
            if (!isNumber(l.op, val)) continue;

            if (!dataOnly.count(prev)) {
                // first-time data declaration — emit as a data word in place
                emitOne(pc++, "data", l.op, prev);
            } else {
                // full 10-instruction runtime store sequence
                emitOne(pc++, "adj",  "2");
                emitOne(pc++, "stl",  "-1");
                emitOne(pc++, "stl",  "0");
                emitOne(pc++, "ldc",  l.op);
                emitOne(pc++, "ldc",  prev);
                emitOne(pc++, "adc",  to_string(cnt));
                emitOne(pc++, "stnl", "0");
                emitOne(pc++, "ldl",  "0");
                emitOne(pc++, "ldl",  "-1");
                emitOne(pc++, "adj",  "-2");
            }
            continue;
        }

        emitOne(pc++, mn, l.op, l.label);
    }

    // generate machine code from emitList
    pc = 0;
    for (auto& e : emitList) {
        string      mn  = e.ins;
        string      op  = e.op;
        int         loc = e.pc;

        // label-only entry: print address and label with no machine code
        if (mn.empty()) {
            lst << setw(8) << setfill('0') << hex << loc << "  ";
            if (!e.label.empty()) lst << e.label << ":";
            lst << "\n";
            continue;
        }

        if (!inst.count(mn)) continue;

        bool         hasOperand = inst[mn].operand;
        int          opcode     = inst[mn].opcode;
        bool         isOffset   = (inst[mn].type == 2);
        bool         isData     = (mn == "data");
        unsigned int code       = 0;
        int          operandVal = 0;

        if (hasOperand && !op.empty())
            resolveOperand(op, loc, isOffset, operandVal, 0, log);

        if (isData)
            code = (unsigned int)operandVal;
        else
            code = ((operandVal & 0xFFFFFF) << 8) | (opcode & 0xFF);

        // write binary word
        obj.write((char*)&code, 4);

        // listing line: address  machineword  [label:] mnemonic [operand]
        lst << setw(8) << setfill('0') << hex << loc << "  "
            << setw(8) << setfill('0') << hex << code << "  ";
        if (!e.label.empty()) lst << e.label << ": ";
        lst << mn;
        if (!op.empty()) lst << " " << op;
        lst << "\n";

        pc++;
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cout << "Usage: asm file.asm" << endl;
        return 1;
    }

    string file = argv[1];

    // check it ends in .asm
    if (file.size() < 4 || file.substr(file.size() - 4) != ".asm") {
        cerr << "Error: please pass a .asm file\n";
        return 1;
    }

    string base = file.substr(0, file.find('.'));

    ifstream fin(file);
    if (!fin) {
        cout << "Error: cannot open " << file << "\n";
        return 1;
    }

    ofstream obj(base + ".obj", ios::binary);
    ofstream lst(base + ".lst");
    ofstream log(base + ".log");

    string line;
    while (getline(fin, line))
        lines.push_back(line);

    pass1(log);

    if (!errors.empty()) {
        sort(errors.begin(), errors.end());
        log << "Assembly failed with errors:\n";
        for (auto& e : errors) {
            string msg = "Line " + to_string(e.first) + " ERROR: " + e.second;
            cerr << msg << "\n";
            log  << msg << "\n";
        }
        return 1;
    }

    pass2(obj, lst, log);

    if (!warnings.empty()) {
        sort(warnings.begin(), warnings.end());
        log << "Warnings:\n";
        for (auto& w : warnings) {
            string msg = "Line " + to_string(w.first) + " WARNING: " + w.second;
            cout << msg << "\n";
            log  << msg << "\n";
        }
    }

    cout << "Assembly complete. Output: " << base << ".obj / .lst / .log\n";
    return 0;
}
