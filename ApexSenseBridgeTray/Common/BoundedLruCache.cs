using System;
using System.Collections.Generic;

namespace ApexSenseBridgeTray.Common
{
    internal sealed class BoundedLruCache<TKey, TValue>
    {
        private readonly int capacity;
        private readonly Dictionary<TKey, LinkedListNode<KeyValuePair<TKey, TValue>>> entries;
        private readonly LinkedList<KeyValuePair<TKey, TValue>> order = new LinkedList<KeyValuePair<TKey, TValue>>();

        public BoundedLruCache(int capacity, IEqualityComparer<TKey> comparer)
        {
            if (capacity < 1) throw new ArgumentOutOfRangeException("capacity");
            this.capacity = capacity;
            entries = new Dictionary<TKey, LinkedListNode<KeyValuePair<TKey, TValue>>>(comparer);
        }

        public int Count => entries.Count;

        public bool TryGet(TKey key, out TValue value)
        {
            LinkedListNode<KeyValuePair<TKey, TValue>> node;
            if (!entries.TryGetValue(key, out node))
            {
                value = default(TValue);
                return false;
            }
            order.Remove(node);
            order.AddFirst(node);
            value = node.Value.Value;
            return true;
        }

        public void Set(TKey key, TValue value)
        {
            LinkedListNode<KeyValuePair<TKey, TValue>> existing;
            if (entries.TryGetValue(key, out existing))
            {
                order.Remove(existing);
            }
            else if (entries.Count >= capacity)
            {
                var oldest = order.Last;
                order.RemoveLast();
                entries.Remove(oldest.Value.Key);
            }
            entries[key] = order.AddFirst(new KeyValuePair<TKey, TValue>(key, value));
        }

        public void Clear()
        {
            entries.Clear();
            order.Clear();
        }
    }
}
