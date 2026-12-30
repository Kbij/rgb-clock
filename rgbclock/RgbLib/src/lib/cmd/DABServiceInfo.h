/*
** RgbClock
** File description:
** DABServiceInfo
*/

#ifndef DABSERVICEINFO_H_
#define DABSERVICEINFO_H_
#include <stdint.h>
#include <string>
#include <vector>

namespace Hardware
{
// Name of a service (AN649, command 0xC0 DAB_GET_SERVICE_INFO)
class DABServiceInfo
{
public:
    DABServiceInfo(const std::vector<uint8_t>& data): VALID(false), CHARSET(), LABEL(), CHAR_ABREV()
    {
        // Byte 0..3: status; a shorter reply is a error or a timeout
        if (data.size() >= 26)
        {
            CHARSET = data[6] & 0x0F;
            LABEL = std::string(data.begin() + 8, data.begin() + 24);
            CHAR_ABREV = data[24] | (data[25] << 8);
            VALID = true;
        }
    }

    // The letters of the label that are marked in the mask.
    // ETSI EN 300 401: the most significant bit belongs to the first letter
    std::string shortLabel() const
    {
        std::string result;
        for (size_t i = 0; i < LABEL.size(); ++i)
        {
            if (CHAR_ABREV & (0x8000 >> i)) result += LABEL[i];
        }
        return result;
    }

    bool VALID;
    uint8_t CHARSET;
    std::string LABEL;
    uint16_t CHAR_ABREV;
};
}

#endif /* !DABSERVICEINFO_H_ */
