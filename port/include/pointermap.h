// Finds what belongs to an object by its address, several times as fast as a std::map, in C++98 too. What is found stays at its place until it is erased
#ifndef POINTERMAP_H
#define POINTERMAP_H
#include <stddef.h>
#include <stdint.h>
#include <vector>

template <class Key, class Value> class PointerMap
{
public:
	PointerMap() : m_count(0) {}
	~PointerMap() { clear(); }

	Value *Find(const Key *key) const
	{
		if (m_slots.empty())
			return NULL;
		for (Entry *entry = m_slots[GetSlot(key)]; entry; entry = entry->m_next)
		{
			if (entry->m_key == key)
				return &entry->m_value;
		}
		return NULL;
	}
	Value &operator[](const Key *key)
	{
		if (Value *found = Find(key))
			return *found;
		if (m_count >= m_slots.size())
			Grow();
		Entry *entry = new Entry(key), *&slot = m_slots[GetSlot(key)];
		entry->m_next = slot;
		slot = entry;
		m_count++;
		return entry->m_value;
	}
	size_t erase(const Key *key)
	{
		for (Entry **next = m_slots.empty() ? NULL : &m_slots[GetSlot(key)]; next && *next; next = &(*next)->m_next)
		{
			Entry *entry = *next;
			if (entry->m_key != key)
				continue;
			*next = entry->m_next;
			delete entry;
			m_count--;
			return 1;
		}
		return 0;
	}
	void clear()
	{
		for (size_t i = 0; i < m_slots.size(); i++)
		{
			while (Entry *entry = m_slots[i])
			{
				m_slots[i] = entry->m_next;
				delete entry;
			}
		}
		m_count = 0;
	}

private:
	struct Entry
	{
		explicit Entry(const Key *key) : m_key(key), m_next(NULL), m_value() {}
		const Key *m_key;
		Entry *m_next;
		Value m_value;
	};
	PointerMap(const PointerMap &);
	void operator=(const PointerMap &);
	size_t GetSlot(const Key *key) const		// their number is a power of 2
	{
		const unsigned int bits = (unsigned int)((uintptr_t)key >> 4) * 2654435761u;
		return (bits ^ bits >> 15) & (m_slots.size() - 1);
	}
	void Grow()
	{
		std::vector<Entry *> old(m_slots.empty() ? 256 : m_slots.size() * 2, (Entry *)NULL);
		old.swap(m_slots);
		for (size_t i = 0; i < old.size(); i++)
		{
			while (Entry *entry = old[i])
			{
				old[i] = entry->m_next;
				Entry *&slot = m_slots[GetSlot(entry->m_key)];
				entry->m_next = slot;
				slot = entry;
			}
		}
	}

	std::vector<Entry *> m_slots;
	size_t m_count;
};

#endif
