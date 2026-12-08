/**
 * Raw Combination Generator - Library for handling and analysis of
 * REliability BLock diagrams.
 *
 * Author: Bartek Musiol (bmusiol@proton.me)
 *
 * See LICENSE
 */
#ifndef _REBL_COMBINATIONGENERATOR_HPP
#define _REBL_COMBINATIONGENERATOR_HPP

#include <cstddef>
#include <utility>
#include <vector>

namespace REBL
{

template <typename T> class CombinationGenerator
{
  public:
    explicit CombinationGenerator(std::vector<T> alphabet)
        : m_alphabet(std::move(alphabet)), m_done(m_alphabet.empty())
    { reset(); }

    void reset()
    {
        if (!m_done) m_indices = {0};
        m_k = 1;
        m_result.reserve(m_alphabet.size());
    }

    std::vector<T> last() { return m_result; }

    std::vector<T> next()
    {
        if (m_done) return {};

        // Build the current combination.
        m_result.clear();

        for (std::size_t i : m_indices) m_result.push_back(m_alphabet[i]);

        // Advance to the next combination of the same size.
        std::size_t i = m_k;

        while (i > 0)
        {
            i--;
            if (m_indices[i] < m_alphabet.size() - m_k + i)
            {
                m_indices[i]++;

                for (std::size_t j = i + 1; j < m_k; j++)
                    m_indices[j] = m_indices[j - 1] + 1;

                return m_result;
            }
        }

        // No more combinations of this size.
        // Increase the combination size.
        if (m_k < m_alphabet.size())
        {
            m_k++;
            m_indices.resize(m_k);

            for (std::size_t j = 0; j < m_k; j++) m_indices[j] = j;
        }
        else m_done = true;

        return m_result;
    }

  private:
    std::vector<T> m_alphabet;
    std::vector<size_t> m_indices;
    size_t m_k{};
    bool m_done;
    std::vector<T> m_result;
};

} // namespace REBL

#endif // _REBL_COMBINATIONGENERATOR_HPP