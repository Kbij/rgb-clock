/*
** EPITECH PROJECT, 2020
** RgbClock
** File description:
** DABFunctionInfo
*/

#ifndef DABFUNCTIONINFO_H_
#define DABFUNCTIONINFO_H_
#include <stdint.h>
#include <vector>
#include <string>
#include <sstream>

namespace Hardware
{
// Version of the running firmware (AN649, command 0x12 GET_FUNC_INFO)
class DABFunctionInfo
{
public:
    DABFunctionInfo(const std::vector<uint8_t>& data): VALID(false), REVEXT(), REVBRANCH(), REVINT(), NOSVN(true), SVNID()
    {
        parse(data);
    }
    ~DABFunctionInfo() {};

    std::string toString() const
    {
        if (!VALID)
        {
            return "unknown";
        }

        std::stringstream ss;
        ss << (int) REVEXT << "." << (int) REVBRANCH << "." << (int) REVINT;
        if (!NOSVN)
        {
            ss << " (SVN " << SVNID << ")";
        }
        return ss.str();
    }

    bool VALID;
    uint8_t REVEXT;    // Major
    uint8_t REVBRANCH; // Minor
    uint8_t REVINT;    // Build
    bool NOSVN;
    uint32_t SVNID;
private:
    void parse(const std::vector<uint8_t>& data)
    {
        // Byte 0..3: status; a shorter reply is a error or a timeout
        if (data.size() >= 12)
        {
            REVEXT = data[4];
            REVBRANCH = data[5];
            REVINT = data[6];
            NOSVN = data[7] & 0x80;
            SVNID = data[8] | (data[9] << 8) | (data[10] << 16) | ((uint32_t) data[11] << 24);
            VALID = true;
        }
    }
};
}
#endif /* !DABFUNCTIONINFO_H_ */
