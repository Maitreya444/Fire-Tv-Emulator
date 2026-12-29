package com.khel.app.library

import android.annotation.SuppressLint
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.leanback.widget.BaseGridView
import androidx.leanback.widget.HorizontalGridView
import androidx.recyclerview.widget.RecyclerView
import com.khel.app.R
import com.khel.app.data.Card

/** The shelves below each other, each with its games side by side. */
class ShelfAdapter<T : Card>(
    private val pictures: PictureLoader,
    private val mark: (T) -> Mark?,
    private val onFocused: (T) -> Unit,
    private val onChosen: (T) -> Unit,
) : RecyclerView.Adapter<ShelfAdapter<T>.ShelfHolder>() {

    var shelves: List<Shelf<T>> = emptyList()
        private set

    /** How far along each shelf you were, by its title. A shelf scrolled off the screen is reused. */
    private val places = HashMap<String, Int>()
    private val sparePictures = RecyclerView.RecycledViewPool().apply { setMaxRecycledViews(0, SPARE_CARDS) }

    @SuppressLint("NotifyDataSetChanged")  // everything can be different
    fun show(shelves: List<Shelf<T>>, keepPlaces: Boolean) {
        if (!keepPlaces) places.clear()
        if (shelves == this.shelves) return
        this.shelves = shelves
        notifyDataSetChanged()
    }

    /** See [CardAdapter.refreshMarks]. */
    fun refreshMarks(list: RecyclerView) {
        for (i in 0 until list.childCount) {
            @Suppress("UNCHECKED_CAST")
            (list.getChildViewHolder(list.getChildAt(i)) as ShelfAdapter<T>.ShelfHolder).refreshMarks()
        }
    }

    override fun getItemCount() = shelves.size

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
        ShelfHolder(LayoutInflater.from(parent.context).inflate(R.layout.shelf, parent, false))

    override fun onBindViewHolder(holder: ShelfHolder, position: Int) = holder.bind(shelves[position])

    inner class ShelfHolder(view: View) : RecyclerView.ViewHolder(view) {
        private val title: TextView = view.findViewById(R.id.shelfTitle)
        private val cards: HorizontalGridView = view.findViewById(R.id.cards)
        private val adapter = CardAdapter(
            pictures,
            mark,
            onFocused = { game, position ->
                places[title.text.toString()] = position
                onFocused(game)
            },
            onChosen,
        )

        init {
            cards.setRecycledViewPool(sparePictures)
            cards.alignAtStart(cards.paddingStart)
            cards.adapter = adapter
        }

        fun bind(shelf: Shelf<T>) {
            title.text = shelf.title
            adapter.show(shelf.games)
            cards.selectedPosition = (places[shelf.title] ?: 0).coerceAtMost(shelf.games.size - 1)
        }

        fun refreshMarks() = adapter.refreshMarks(cards)
    }

    private companion object {
        const val SPARE_CARDS = 24
    }
}

/** What you are on stays in one place, [offsetPx] from the start; the rest moves past it. */
fun BaseGridView.alignAtStart(offsetPx: Int) {
    windowAlignment = BaseGridView.WINDOW_ALIGN_LOW_EDGE
    windowAlignmentOffset = offsetPx
    windowAlignmentOffsetPercent = BaseGridView.WINDOW_ALIGN_OFFSET_PERCENT_DISABLED
    itemAlignmentOffset = 0
    itemAlignmentOffsetPercent = BaseGridView.ITEM_ALIGN_OFFSET_PERCENT_DISABLED
}
